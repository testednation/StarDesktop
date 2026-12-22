// ============================================================================
// 4.76.0 AirBridge-style room sharing, native clean-room implementation.
// Feature inspiration: ursishant/airbridge (Apache-2.0) public README feature
// list. No upstream code used; built on StarDrop (LocalSend peers, :8974 web
// drop port, QR encoder, stored-ZIP writer). See docs/airbridge.md.
// Server is OFF until ":airbridge on". LAN/private source IPs only.
// 4.77.0: WebSocket push, drag-start flyout, hub customization, autostart and
// optional HTTPS live in feat_v477_airbridge.h (included right after this
// file); the Ab477* hooks below are implemented there.
// ============================================================================

// ---- 4.77.0 hooks (implemented in feat_v477_airbridge.h) -------------------
struct Ab477Theme { COLORREF bg, card, text, muted, accent, onAccent; bool light = false, confetti = true; };
static Ab477Theme Ab477GetTheme();
static void Ab477OnServerStart();
static void Ab477OnServerStop();
static void Ab477Broadcast(const std::string& json, const std::string& onlyDev = "");
static void Ab477PresenceChanged();
static void Ab477CloseDevice(const std::string& devId);
static bool Ab477WsUpgrade(SOCKET s, const std::string& head, const std::string& devId,
                           bool isHost, const std::string& leftover);
static bool Ab477Command(const std::wstring& low, const std::wstring& arg);
static std::string Ab477StateJsonExtra(bool isHost, const std::string& devId);
static std::wstring Ab477StatusExtra();
static void Ab477FlyoutPaintExtra(Graphics& g, RECT rc);
static void Ab477OnTransferComplete(const std::wstring& name, const std::string& fromDev, bool toast);
static bool Ab477SetHub(const std::string& accentHex, const std::string& theme, int confetti);
static int Ab477FindPhone(const std::string& toDev);
static bool Ab477TlsSend(void* ctx, const char* p, size_t n);
static int Ab477TlsRecv(void* ctx, char* p, int n);   // >0 bytes, 0 close, -2 timeout, -1 error
static void Ab477TlsClose(void* ctx);
// ---- 4.78.0 hooks (implemented in feat_v478_airbridge.h, included at the
// end of feat_v477_airbridge.h) ---------------------------------------------
static volatile LONG g_ab478ServiceMode = 0;   // 1 in --airbridge-service process
static bool Ab478ServiceMode() { return InterlockedCompareExchange(&g_ab478ServiceMode, 0, 0) != 0; }
// Toasts are UI: never shown from the headless service (session 0).
static void AbTip(const std::wstring& title, const std::wstring& text, int anchorX,
                  bool balloon, HICON icon, DWORD kind, const struct TrayIcon* owner) {
    if (Ab478ServiceMode()) { if (icon) DestroyIcon(icon); return; }
    TipShow(title, text, anchorX, balloon, icon, kind, owner);
}
static std::wstring g_ab478VaultOverride;      // service snapshot vault path
static thread_local std::string g_ab478CorsOrigin;  // chrome-extension:// origin, if any
static bool Ab478HandleRoute(SOCKET s, const std::string& method, const std::string& path,
                             const std::string& target, const std::string& head,
                             const std::string& ip, bool isHost, bool authed,
                             const std::string& devId,
                             const std::function<std::string(long long)>& readBody);
static bool Ab478ExtAuth(const std::string& head, const std::string& ip, std::string& devIdOut);
static bool Ab478Command(const std::wstring& low, const std::wstring& arg);
static void Ab478OnServerStart();
static void Ab478OnServerStop();
static std::wstring Ab478StatusExtra();
static std::string Ab478StateJsonExtra();
static int Ab478PushToDevice(const std::string& devId, const std::string& title,
                             const std::string& body, bool find);
static std::string Ab478BuildSanExtension();
static bool Ab478CertHasSans(const void* certCtx);
static std::wstring Ab478CertSansText();
static bool Ab478DeletePath(const std::wstring& path);
// 4.81.0 feat_v481_airbridge.h hooks
static bool Ab481ExtAuth(const std::string& head, const std::string& ip,
                         std::string& devIdOut);
static bool Ab481Command(const std::wstring& low, const std::wstring& arg);
static bool Ab481HandleRoute(SOCKET s, const std::string& method,
    const std::string& path, const std::string& target,
    const std::string& head, const std::string& ip, bool isHost,
    bool authed, const std::string& devId,
    const std::function<std::string(long long)>& readBody);
static void Ab481OnServerStart();
static void Ab481OnServerStop();
static std::wstring Ab481StatusExtra();
static std::string Ab481StateJsonExtra(bool isHost);
static bool Ab481DragEval(struct Ab477DragInputs in, POINT down,
                          unsigned long long downTick);
static bool Ab481OnDeviceApproved(const std::string& id);
static bool Ab481OnDeviceKicked(const std::string& id);
static bool Ab481OnDeviceLeave(const std::string& id);
static std::string Ab481ExtTokenIssue(const std::string& label,
    bool approved, const std::string& ip, std::string& idOut);
static void Ab477DragGather(struct Ab477DragInputs& in, POINT down, POINT cur, HCURSOR& firstCursor);
static void Ab478PureSelfTest(int& checks, int& fails);   // pure section of feat_v478
static std::string Ab478TokenMake(const std::string& secret, const std::string& devId, long long expiry);
// Per-connection TLS context (HTTPS listener); null on plain HTTP threads.
// AbSendAll/AbRecv route through it so every handler works over both.
static thread_local void* g_abTlsCtx = nullptr;
static int AbRecv(SOCKET s, char* p, int n) {
    if (g_abTlsCtx) return Ab477TlsRecv(g_abTlsCtx, p, n);
    int r = recv(s, p, n, 0);
    if (r == SOCKET_ERROR && WSAGetLastError() == WSAETIMEDOUT) return -2;
    return r;
}

// ---- pure logic (self-tested) ---------------------------------------------
static std::string AbSha256Raw(const std::string& in) {
    Sha256Ctx c; c.Init(); c.Update((const uint8_t*)in.data(), in.size());
    std::wstring hex = c.FinalHex();
    std::string out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        auto hv = [](wchar_t ch) { return ch <= L'9' ? ch - L'0' : ch - L'a' + 10; };
        out.push_back((char)(hv(hex[i]) * 16 + hv(hex[i + 1])));
    }
    return out;
}
static std::string AbHex(const std::string& raw) {
    static const char* H = "0123456789abcdef"; std::string o;
    for (unsigned char c : raw) { o += H[c >> 4]; o += H[c & 15]; }
    return o;
}
static std::string AbHmacSha256Hex(const std::string& key, const std::string& msg) {
    std::string k = key.size() > 64 ? AbSha256Raw(key) : key;
    k.resize(64, '\0');
    std::string ipad(64, '\0'), opad(64, '\0');
    for (int i = 0; i < 64; ++i) { ipad[i] = (char)(k[i] ^ 0x36); opad[i] = (char)(k[i] ^ 0x5c); }
    return AbHex(AbSha256Raw(opad + AbSha256Raw(ipad + msg)));
}
static bool AbConstTimeEq(const std::string& a, const std::string& b) {
    size_t n = a.size() > b.size() ? a.size() : b.size();
    unsigned diff = (unsigned)(a.size() ^ b.size());
    for (size_t i = 0; i < n; ++i) {
        unsigned ca = i < a.size() ? (unsigned char)a[i] : 0;
        unsigned cb = i < b.size() ? (unsigned char)b[i] : 0;
        diff |= ca ^ cb;
    }
    return diff == 0;
}
struct AbPinRate { int fails = 0; int lockCount = 0; ULONGLONG lockUntil = 0; };
// Returns: 1 ok, 0 wrong PIN, -1 locked out. 5 fails -> lock 5s,10s,20s... cap 300s.
static int AbPinAttempt(AbPinRate& st, bool pinOk, ULONGLONG now) {
    if (now < st.lockUntil) return -1;
    if (pinOk) { st.fails = 0; st.lockCount = 0; st.lockUntil = 0; return 1; }
    if (++st.fails >= 5) {
        ULONGLONG secs = 5ULL << (st.lockCount < 6 ? st.lockCount : 6);
        if (secs > 300) secs = 300;
        st.lockUntil = now + secs * 1000ULL;
        st.lockCount++; st.fails = 0;
    }
    return 0;
}
static std::string AbSessionMake(const std::string& secret, const std::string& devId, long long expiry) {
    std::string body = devId + "." + std::to_string(expiry);
    return body + "." + AbHmacSha256Hex(secret, body);
}
static bool AbSessionVerify(const std::string& secret, const std::string& cookie, long long now, std::string& devIdOut) {
    size_t p1 = cookie.find('.'); if (p1 == std::string::npos) return false;
    size_t p2 = cookie.find('.', p1 + 1); if (p2 == std::string::npos) return false;
    std::string dev = cookie.substr(0, p1);
    long long exp = _atoi64(cookie.substr(p1 + 1, p2 - p1 - 1).c_str());
    if (dev.empty() || exp <= now) return false;
    std::string expect = AbHmacSha256Hex(secret, cookie.substr(0, p2));
    if (!AbConstTimeEq(expect, cookie.substr(p2 + 1))) return false;
    devIdOut = dev; return true;
}
// Resolve a client-supplied relative path inside the vault. Rejects absolute
// paths, drive letters, ".." and empty components; sanitizes each component.
static bool AbVaultResolve(const std::wstring& vault, const std::wstring& rel, std::wstring& out) {
    if (rel.empty()) { out = vault; return true; }
    std::wstring r = rel;
    for (auto& c : r) if (c == L'/') c = L'\\';
    if (r[0] == L'\\' || r.find(L':') != std::wstring::npos) return false;
    std::wstring cur = vault;
    size_t pos = 0;
    while (pos <= r.size()) {
        size_t bs = r.find(L'\\', pos);
        std::wstring comp = r.substr(pos, bs == std::wstring::npos ? std::wstring::npos : bs - pos);
        if (comp == L".." || comp == L".") return false;
        if (!comp.empty()) cur += L"\\" + SanitizeFileLeaf(comp);
        if (bs == std::wstring::npos) break;
        pos = bs + 1;
    }
    out = cur; return true;
}
enum AbAdmit { AB_ADMIT_OK = 0, AB_ADMIT_FULL = 1, AB_ADMIT_PENDING = 2, AB_ADMIT_KICKED = 3 };
static AbAdmit AbRoomAdmit(int capacity, int currentOnline, bool whitelist, bool approved, bool kicked, bool alreadyIn) {
    if (kicked) return AB_ADMIT_KICKED;
    if (whitelist && !approved) return AB_ADMIT_PENDING;
    if (!alreadyIn && capacity > 0 && currentOnline >= capacity) return AB_ADMIT_FULL;
    return AB_ADMIT_OK;
}
struct AbClipState { std::string lastAppliedHash; std::string lastSentHash; };
// Host clipboard changed: sync it out unless it is the text a peer just set.
static bool AbClipHostShouldSync(const AbClipState& st, const std::string& hash) {
    return !hash.empty() && hash != st.lastAppliedHash && hash != st.lastSentHash;
}
// Peer clipboard arrived: apply unless it echoes what we already sent/applied.
static bool AbClipPeerShouldApply(const AbClipState& st, const std::string& hash) {
    return !hash.empty() && hash != st.lastAppliedHash && hash != st.lastSentHash;
}
// Parse a CF_HDROP file list payload (double-null-terminated wide strings).
static std::vector<std::wstring> AbParseDropList(const wchar_t* p, size_t maxChars) {
    std::vector<std::wstring> out;
    if (!p) return out;
    size_t i = 0;
    while (i < maxChars && p[i]) {
        size_t j = i; while (j < maxChars && p[j]) ++j;
        out.emplace_back(p + i, p + j);
        i = j + 1;
        if (out.size() >= 512) break;
    }
    return out;
}
// Stored-ZIP local header (bulk download streaming); CRC/size known up front.
static std::string AbZipLocalHeader(const std::string& name, uint32_t crc, uint64_t size) {
    std::string h; h.resize(30);
    auto put32 = [&](size_t off, uint32_t v) { memcpy(&h[off], &v, 4); };
    auto put16 = [&](size_t off, uint16_t v) { memcpy(&h[off], &v, 2); };
    put32(0, 0x04034b50u); put16(4, 20); put16(6, 0x0800); put16(8, 0);
    put16(10, 0); put16(12, 0x21); put32(14, crc);
    put32(18, (uint32_t)size); put32(22, (uint32_t)size);
    put16(26, (uint16_t)name.size()); put16(28, 0);
    h += name; return h;
}
static std::string AbZipCentralHeader(const std::string& name, uint32_t crc, uint64_t size, uint64_t localOff) {
    std::string h; h.resize(46);
    auto put32 = [&](size_t off, uint32_t v) { memcpy(&h[off], &v, 4); };
    auto put16 = [&](size_t off, uint16_t v) { memcpy(&h[off], &v, 2); };
    put32(0, 0x02014b50u); put16(4, 20); put16(6, 20); put16(8, 0x0800); put16(10, 0);
    put16(12, 0); put16(14, 0x21); put32(16, crc);
    put32(20, (uint32_t)size); put32(24, (uint32_t)size);
    put16(28, (uint16_t)name.size()); put32(42, (uint32_t)localOff);
    h += name; return h;
}
static bool AbIsPrivateIp(const std::string& ip) {
    unsigned a = 0, b = 0;
    if (sscanf_s(ip.c_str(), "%u.%u", &a, &b) < 1) return false;
    return a == 10 || a == 127 || (a == 172 && b >= 16 && b <= 31) ||
           (a == 192 && b == 168) || (a == 169 && b == 254);
}

// ---- settings / state ------------------------------------------------------
struct AbSettings {
    std::wstring room = L"StarDesktop Room";
    std::wstring pin;               // empty = no PIN
    int capacity = 0;               // 0 = unlimited
    bool uploads = true, clipSync = false, chat = true, whitelist = false, pinInQr = false;
};
struct AbDevice {
    std::string id, name, ip;
    bool approved = false, kicked = false;
    ULONGLONG lastSeen = 0;
};
struct AbChatMsg { long long seq = 0; std::string from, to, text; bool ping = false; };
struct AbShareRec { std::string token, rel, toDev; int quota = 1; long long expiry = 0; };
static AbSettings g_abSet;
static bool g_abLoaded = false;
static volatile LONG g_abRunning = 0;
static CRITICAL_SECTION g_abCs; static volatile LONG g_abCsInit = 0;
static std::string g_abSecret;
static std::map<std::string, AbDevice> g_abDevices;
static std::map<std::string, AbPinRate> g_abPinRates;
static std::vector<AbChatMsg> g_abChat; static long long g_abChatSeq = 0;
static std::vector<AbShareRec> g_abShares;
static std::string g_abClipText, g_abClipFrom; static long long g_abClipSeq = 0;
static AbClipState g_abClipState;
static std::wstring AbVaultDir() {
    if (!g_ab478VaultOverride.empty()) {   // service snapshot path
        CreateDirectoryW(g_ab478VaultOverride.c_str(), nullptr);
        return g_ab478VaultOverride;
    }
    std::wstring d = DropDownloadsDir() + L"\\Vault";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}
static void AbEnsureInit() {
    EnsureCsOnce(&g_abCsInit, &g_abCs);
    if (g_abLoaded) return;
    g_abLoaded = true;
    { std::wstring v = RegGetStr(L"AbRoom"); if (!v.empty()) g_abSet.room = v; }
    g_abSet.pin = RegGetStr(L"AbPin");
    g_abSet.capacity = (int)RegGetDword(L"AbCapacity", 0);
    g_abSet.uploads = RegGetDword(L"AbUploads", 1) != 0;
    g_abSet.clipSync = RegGetDword(L"AbClipSync", 0) != 0;
    g_abSet.chat = RegGetDword(L"AbChat", 1) != 0;
    g_abSet.whitelist = RegGetDword(L"AbWhitelist", 0) != 0;
    g_abSet.pinInQr = RegGetDword(L"AbPinInQr", 0) != 0;
    // per-boot secret
    unsigned char rnd[32] = {};
    typedef BOOLEAN (WINAPI* RtlGenRandomFn)(PVOID, ULONG);
    HMODULE adv = GetModuleHandleW(L"advapi32.dll");
    RtlGenRandomFn rg = adv ? (RtlGenRandomFn)GetProcAddress(adv, "SystemFunction036") : nullptr;
    if (!rg || !rg(rnd, sizeof(rnd))) {
        uint64_t v = GetTickCount64() ^ ((uint64_t)GetCurrentProcessId() << 32);
        for (int i = 0; i < 32; ++i) { v = v * 6364136223846793005ULL + 1442695040888963407ULL; rnd[i] = (unsigned char)(v >> 33); }
    }
    g_abSecret = AbHex(std::string((const char*)rnd, sizeof(rnd)));
}
static void AbSaveSettings() {
    RegSetStr(L"AbRoom", g_abSet.room); RegSetStr(L"AbPin", g_abSet.pin);
    RegSetDword(L"AbCapacity", (DWORD)g_abSet.capacity);
    RegSetDword(L"AbUploads", g_abSet.uploads ? 1 : 0);
    RegSetDword(L"AbClipSync", g_abSet.clipSync ? 1 : 0);
    RegSetDword(L"AbChat", g_abSet.chat ? 1 : 0);
    RegSetDword(L"AbWhitelist", g_abSet.whitelist ? 1 : 0);
    RegSetDword(L"AbPinInQr", g_abSet.pinInQr ? 1 : 0);
}
static bool AirBridgeRunning() { return InterlockedCompareExchange(&g_abRunning, 0, 0) != 0; }
static std::wstring AbRoomUrl() {
    std::wstring url = L"http://" + DropGetLanIp() + L":8974/";
    if (g_abSet.pinInQr && !g_abSet.pin.empty()) url += L"?pin=" + g_abSet.pin;
    return url;
}
static std::string AbRandomHex(int bytes) {
    unsigned char rnd[32] = {};
    typedef BOOLEAN (WINAPI* RtlGenRandomFn)(PVOID, ULONG);
    HMODULE adv = GetModuleHandleW(L"advapi32.dll");
    RtlGenRandomFn rg = adv ? (RtlGenRandomFn)GetProcAddress(adv, "SystemFunction036") : nullptr;
    if (!rg || !rg(rnd, (ULONG)bytes)) {
        uint64_t v = GetTickCount64() ^ ((uint64_t)GetCurrentThreadId() << 16);
        for (int i = 0; i < bytes; ++i) { v = v * 2862933555777941757ULL + 3037000493ULL; rnd[i] = (unsigned char)(v >> 40); }
    }
    return AbHex(std::string((const char*)rnd, (size_t)bytes));
}
static std::wstring AbUniquePath(const std::wstring& wanted) {
    if (GetFileAttributesW(wanted.c_str()) == INVALID_FILE_ATTRIBUTES) return wanted;
    std::wstring dir = DirOf(wanted), leaf = FileNameOf(wanted), ext = ExtOf(leaf);
    std::wstring stem = ext.empty() ? leaf : leaf.substr(0, leaf.size() - ext.size());
    for (int i = 2; i < 10000; ++i) {
        std::wstring cand = dir + L"\\" + stem + L" (" + std::to_wstring(i) + L")" + ext;
        if (GetFileAttributesW(cand.c_str()) == INVALID_FILE_ATTRIBUTES) return cand;
    }
    return wanted;
}
static void AbEnsureParentDirs(const std::wstring& filePath) {
    std::wstring dir = DirOf(filePath);
    std::wstring cur;
    size_t pos = 0;
    while (pos <= dir.size()) {
        size_t bs = dir.find(L'\\', pos);
        std::wstring part = dir.substr(0, bs == std::wstring::npos ? std::wstring::npos : bs);
        if (part.size() > 2) CreateDirectoryW(part.c_str(), nullptr);
        if (bs == std::wstring::npos) break;
        pos = bs + 1;
    }
}
static bool AbCopyRecursive(const std::wstring& src, const std::wstring& dstDir, int& copied) {
    DWORD attr = GetFileAttributesW(src.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return false;
    std::wstring dst = AbUniquePath(dstDir + L"\\" + FileNameOf(src));
    if (attr & FILE_ATTRIBUTE_DIRECTORY) {
        CreateDirectoryW(dst.c_str(), nullptr);
        WIN32_FIND_DATAW fd = {};
        HANDLE h = FindFirstFileW((src + L"\\*").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                std::wstring name = fd.cFileName;
                if (name == L"." || name == L"..") continue;
                AbCopyRecursive(src + L"\\" + name, dst, copied);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        return true;
    }
    if (CopyFileW(src.c_str(), dst.c_str(), TRUE)) { copied++; return true; }
    return false;
}

// ---- HTTP helpers ----------------------------------------------------------
static bool AbSendAll(SOCKET s, const char* p, size_t n) {
    if (g_abTlsCtx) return Ab477TlsSend(g_abTlsCtx, p, n);
    while (n > 0) { int r = send(s, p, (int)(n > 65536 ? 65536 : n), 0); if (r <= 0) return false; p += r; n -= (size_t)r; }
    return true;
}
static void AbRespond(SOCKET s, int code, const std::string& ctype, const std::string& body, const std::string& extra = "") {
    const char* reason = code == 200 ? "OK" : code == 206 ? "Partial Content" : code == 400 ? "Bad Request" :
        code == 401 ? "Unauthorized" : code == 403 ? "Forbidden" : code == 404 ? "Not Found" :
        code == 409 ? "Conflict" : code == 429 ? "Too Many Requests" : "Error";
    std::string h = "HTTP/1.1 " + std::to_string(code) + " " + reason + "\r\nContent-Type: " + ctype +
        "\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n"
        "X-Content-Type-Options: nosniff\r\n" +
        (g_ab478CorsOrigin.empty() ? std::string()
            : "Access-Control-Allow-Origin: " + g_ab478CorsOrigin + "\r\n") +
        extra + "\r\n";
    AbSendAll(s, h.data(), h.size()); AbSendAll(s, body.data(), body.size());
}
static void AbJson(SOCKET s, int code, const std::string& body, const std::string& extra = "") {
    AbRespond(s, code, "application/json", body, extra);
}
static std::string AbJsonGetStr(const std::string& js, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t p = js.find(pat); if (p == std::string::npos) return "";
    size_t col = js.find(':', p + pat.size()); if (col == std::string::npos) return "";
    size_t q = js.find('"', col + 1); if (q == std::string::npos) return "";
    std::string out;
    for (size_t i = q + 1; i < js.size(); ++i) {
        char c = js[i];
        if (c == '\\' && i + 1 < js.size()) {
            char e = js[++i];
            if (e == 'n') out += '\n'; else if (e == 't') out += '\t'; else if (e == 'r') out += '\r';
            else if (e == 'u' && i + 4 < js.size()) {
                unsigned cp = (unsigned)strtoul(js.substr(i + 1, 4).c_str(), nullptr, 16); i += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 < js.size() && js[i + 1] == '\\' && js[i + 2] == 'u') {
                    unsigned lo = (unsigned)strtoul(js.substr(i + 3, 4).c_str(), nullptr, 16);
                    if (lo >= 0xDC00 && lo <= 0xDFFF) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i += 6; }
                }
                wchar_t wbuf[3] = {}; int wn = 0;
                if (cp < 0x10000) wbuf[wn++] = (wchar_t)cp;
                else { cp -= 0x10000; wbuf[wn++] = (wchar_t)(0xD800 + (cp >> 10)); wbuf[wn++] = (wchar_t)(0xDC00 + (cp & 0x3FF)); }
                out += StToUtf8(std::wstring(wbuf, (size_t)wn));
            } else out += e;
            continue;
        }
        if (c == '"') break;
        out += c;
    }
    return out;
}
static std::vector<std::string> AbJsonGetStrArray(const std::string& js, const std::string& key) {
    std::vector<std::string> out;
    std::string pat = "\"" + key + "\"";
    size_t p = js.find(pat); if (p == std::string::npos) return out;
    size_t lb = js.find('[', p); size_t rb = js.find(']', p);
    if (lb == std::string::npos || rb == std::string::npos || rb < lb) return out;
    for (size_t i = lb; i < rb; ++i) {
        if (js[i] != '"') continue;
        std::string one = "{\"v\":" + js.substr(i, rb - i) + "}";
        std::string v = AbJsonGetStr(one, "v");
        out.push_back(v);
        // advance past this string literal
        size_t j = i + 1;
        while (j < rb) { if (js[j] == '\\') j += 2; else if (js[j] == '"') break; else ++j; }
        i = j;
        if (out.size() >= 1000) break;
    }
    return out;
}
static std::string AbQueryParam(const std::string& target, const std::string& key) {
    size_t q = target.find('?'); if (q == std::string::npos) return "";
    std::string qs = target.substr(q + 1);
    size_t pos = 0;
    while (pos <= qs.size()) {
        size_t amp = qs.find('&', pos);
        std::string kv = qs.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
        size_t eq = kv.find('=');
        if (eq != std::string::npos && kv.substr(0, eq) == key) return UrlDecode(kv.substr(eq + 1));
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return "";
}
static std::string AbHeaderVal(const std::string& head, const std::string& nameLower) {
    std::string low = head;
    for (auto& c : low) c = (char)tolower((unsigned char)c);
    std::string pat = "\r\n" + nameLower + ":";
    size_t p = low.find(pat); if (p == std::string::npos) return "";
    size_t v = p + pat.size();
    size_t e = head.find("\r\n", v); if (e == std::string::npos) e = head.size();
    std::string val = head.substr(v, e - v);
    size_t b = val.find_first_not_of(" \t"); if (b == std::string::npos) return "";
    return val.substr(b);
}
static std::string AbMimeOf(const std::wstring& path) {
    std::wstring e = Lower(ExtOf(path));
    if (e == L".png") return "image/png"; if (e == L".jpg" || e == L".jpeg") return "image/jpeg";
    if (e == L".gif") return "image/gif"; if (e == L".webp") return "image/webp";
    if (e == L".svg") return "image/svg+xml"; if (e == L".bmp") return "image/bmp";
    if (e == L".mp4" || e == L".m4v") return "video/mp4"; if (e == L".webm") return "video/webm";
    if (e == L".mov") return "video/quicktime";
    if (e == L".mp3") return "audio/mpeg"; if (e == L".wav") return "audio/wav";
    if (e == L".ogg") return "audio/ogg"; if (e == L".m4a") return "audio/mp4";
    if (e == L".pdf") return "application/pdf";
    if (e == L".txt" || e == L".md" || e == L".log" || e == L".csv" || e == L".json" ||
        e == L".xml" || e == L".ini" || e == L".cpp" || e == L".h" || e == L".js" || e == L".py")
        return "text/plain; charset=utf-8";
    return "application/octet-stream";
}
static void AbSendFile(SOCKET s, const std::wstring& path, bool attachment, const std::string& rangeHdr) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) { AbJson(s, 404, "{\"error\":\"not found\"}"); return; }
    LARGE_INTEGER li = {}; GetFileSizeEx(f, &li);
    long long total = li.QuadPart, start = 0, end = total - 1;
    int code = 200;
    if (!rangeHdr.empty() && total > 0) {
        long long a = -1, b = -1;
        if (sscanf_s(rangeHdr.c_str(), "bytes=%lld-%lld", &a, &b) >= 1 && a >= 0 && a < total) {
            start = a; end = (b >= a && b < total) ? b : total - 1; code = 206;
        }
    }
    long long len = total == 0 ? 0 : end - start + 1;
    std::string leaf = StToUtf8(FileNameOf(path));
    std::string h = "HTTP/1.1 " + std::to_string(code) + (code == 206 ? " Partial Content" : " OK") +
        "\r\nContent-Type: " + AbMimeOf(path) + "\r\nContent-Length: " + std::to_string(len) +
        "\r\nAccept-Ranges: bytes\r\nX-Content-Type-Options: nosniff\r\n"
        "Content-Security-Policy: sandbox\r\nConnection: close\r\n";
    if (code == 206) h += "Content-Range: bytes " + std::to_string(start) + "-" + std::to_string(end) + "/" + std::to_string(total) + "\r\n";
    if (attachment) h += "Content-Disposition: attachment; filename*=UTF-8''" + UrlEncode(leaf) + "\r\n";
    h += "\r\n";
    AbSendAll(s, h.data(), h.size());
    LARGE_INTEGER off; off.QuadPart = start; SetFilePointerEx(f, off, nullptr, FILE_BEGIN);
    std::vector<char> buf(65536);
    long long left = len;
    while (left > 0) {
        DWORD want = (DWORD)(left > (long long)buf.size() ? buf.size() : left), rd = 0;
        if (!ReadFile(f, buf.data(), want, &rd, nullptr) || rd == 0) break;
        if (!AbSendAll(s, buf.data(), rd)) break;
        left -= rd;
    }
    CloseHandle(f);
}
struct AbVaultEntry { std::wstring rel, name; bool dir = false; long long size = 0; long long mtime = 0; };
static void AbListVault(const std::wstring& absDir, const std::wstring& relDir, std::vector<AbVaultEntry>& out) {
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((absDir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        if (name.size() > 5 && name.substr(name.size() - 5) == L".part") continue;
        AbVaultEntry e; e.name = name; e.rel = relDir.empty() ? name : relDir + L"\\" + name;
        e.dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        e.size = ((long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        ULARGE_INTEGER ft; ft.LowPart = fd.ftLastWriteTime.dwLowDateTime; ft.HighPart = fd.ftLastWriteTime.dwHighDateTime;
        e.mtime = (long long)(ft.QuadPart / 10000000ULL) - 11644473600LL;
        out.push_back(e);
        if (out.size() >= 5000) break;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(out.begin(), out.end(), [](const AbVaultEntry& a, const AbVaultEntry& b) {
        if (a.dir != b.dir) return a.dir > b.dir;
        return Lower(a.name) < Lower(b.name);
    });
}
static int AbOnlineCountLocked() {
    ULONGLONG now = GetTickCount64(); int n = 0;
    for (auto& kv : g_abDevices) if (!kv.second.kicked && kv.second.approved && now - kv.second.lastSeen < 30000) ++n;
    return n;
}
static std::string AbBatteryJson() {
    SYSTEM_POWER_STATUS sps = {};
    if (!GetSystemPowerStatus(&sps) || (sps.BatteryFlag & 128) || sps.BatteryLifePercent == 255)
        return "{\"pct\":-1,\"ac\":true}";
    return "{\"pct\":" + std::to_string((int)sps.BatteryLifePercent) +
           ",\"ac\":" + std::string(sps.ACLineStatus == 1 ? "true" : "false") + "}";
}

// ---- zero-install browser client -------------------------------------------
static std::string AbWebUiHtml() {
    return std::string(R"ABHTML(<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="theme-color" content="#0d1117">
<link rel="manifest" href="/manifest.webmanifest">
<link rel="icon" href="/icon-192.png">
<link rel="apple-touch-icon" href="/icon-192.png">
<meta name="mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
<title>StarDesktop AirBridge</title><style>
:root{--bg:#0d1117;--card:#161b22;--input:#0d1117;--text:#f0f6fc;--muted:#8b949e;--border:#30363d;--accent:#58a6ff;--ghost:#21262d}
html[data-theme=light]{--bg:#f6f8fa;--card:#ffffff;--input:#ffffff;--text:#1f2328;--muted:#59636e;--border:#d1d9e0;--ghost:#eaeef2}
body{margin:0;background:var(--bg);color:var(--text);font-family:-apple-system,Segoe UI,Roboto,sans-serif}
header{padding:14px 18px;background:var(--card);border-bottom:1px solid var(--border);display:flex;gap:12px;align-items:center;flex-wrap:wrap}
h1{font-size:18px;margin:0;color:var(--accent)}.muted{color:var(--muted);font-size:13px}
main{max-width:980px;margin:0 auto;padding:16px}
.card{background:var(--card);border:1px solid var(--border);border-radius:14px;padding:16px;margin-bottom:14px}
button{background:#238636;color:#fff;border:0;border-radius:10px;padding:9px 14px;font-size:14px;cursor:pointer}
button.alt{background:var(--accent)}button.ghost{background:var(--ghost);color:var(--text)}button.danger{background:#b62324}
input,textarea,select{background:var(--input);color:var(--text);border:1px solid var(--border);border-radius:10px;padding:9px}
input[type=color]{padding:2px;width:52px;height:38px}
.swatch{width:26px;height:26px;border-radius:8px;border:2px solid var(--border);cursor:pointer;padding:0}
#grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(150px,1fr));gap:10px}
.item{background:var(--input);border:1px solid var(--border);border-radius:12px;padding:10px;word-break:break-all;font-size:13px}
.item img{width:100%;height:90px;object-fit:cover;border-radius:8px}
.row{display:flex;gap:8px;align-items:center;flex-wrap:wrap}
#chatlog{height:180px;overflow:auto;background:var(--input);border:1px solid var(--border);border-radius:10px;padding:10px;font-size:14px}
#pinpad{display:none;text-align:center}#pinpad input{font-size:28px;letter-spacing:12px;text-align:center;width:180px}
#preview{display:none;position:fixed;inset:0;background:rgba(0,0,0,.85);z-index:9;padding:20px;box-sizing:border-box}
#preview .box{max-width:900px;margin:0 auto;background:var(--card);border-radius:14px;padding:16px;max-height:92vh;overflow:auto}
#preview img,#preview video{max-width:100%}#preview iframe{width:100%;height:70vh;border:0;background:#fff}
#preview pre{white-space:pre-wrap}
progress{width:100%;height:14px}
#palette{display:none;position:fixed;inset:0;background:rgba(0,0,0,.6);z-index:20;padding:12vh 16px 16px;box-sizing:border-box}
#palette .box{max-width:560px;margin:0 auto;background:var(--card);border:1px solid var(--border);border-radius:14px;padding:12px}
#palInput{width:100%;box-sizing:border-box;font-size:16px}
.palItem{padding:10px;border-radius:10px;cursor:pointer}
.palItem.sel{background:var(--accent);color:#fff}
#conf{position:fixed;inset:0;pointer-events:none;z-index:30;display:none}
#banner{display:none;position:fixed;top:14px;left:50%;transform:translateX(-50%);background:var(--accent);color:#fff;
 padding:12px 20px;border-radius:14px;z-index:40;font-weight:bold;box-shadow:0 8px 30px rgba(0,0,0,.4)}
kbd{background:var(--ghost);border:1px solid var(--border);border-radius:5px;padding:1px 6px;font-size:12px}
</style></head><body>
<header><h1 id="room">AirBridge</h1><span class="muted" id="meta"></span>
<span class="muted" id="wsstate"></span>
<span style="flex:1"></span><span class="muted" id="battery"></span>
<button class="ghost" onclick="openPalette()">Commands <kbd>Ctrl+K</kbd></button>
<button class="ghost" onclick="toggleView()" id="viewbtn">List view</button></header>
<main>
<div class="card" id="pinpad"><h2>Enter room PIN</h2>
<input id="pin" inputmode="numeric" maxlength="4" placeholder="----"><br><br>
<input id="devname" placeholder="Your device name"><br><br>
<button onclick="join()">Join room</button><p class="muted" id="pinmsg"></p></div>
<div id="app" style="display:none">
<div class="card"><div class="row">
<input type="file" id="files" multiple>
<input type="file" id="folder" webkitdirectory multiple>
<button onclick="uploadSel()">Upload</button>
<button class="alt" onclick="document.getElementById('folder').click()">Upload folder</button>
</div><p class="muted">Drag &amp; drop files or folders anywhere on this page. Large files upload in resumable chunks.</p>
<progress id="prog" value="0" max="100" style="display:none"></progress><p class="muted" id="upmsg"></p></div>
<div class="card"><div class="row"><b>Vault</b><span class="muted" id="crumb"></span><span style="flex:1"></span>
<button class="ghost" onclick="upDir()">Up</button>
<button class="alt" onclick="bulkZip()">Download selected (ZIP)</button>
<button class="danger" onclick="bulkDel()">Delete selected</button>
<button class="ghost" onclick="loadFiles()">Refresh</button></div>
<div id="grid" style="margin-top:12px"></div><div id="list"></div></div>
<div class="card"><b>People</b><div id="people" class="muted"></div>
<div class="row" style="margin-top:8px"><button class="ghost" onclick="pingHost()">Ping host (chime)</button></div></div>
<div class="card" id="clipcard"><b>Clipboard sync</b>
<textarea id="clip" rows="3" style="width:100%;box-sizing:border-box" placeholder="Text / URL to send to the room"></textarea>
<div class="row"><button onclick="sendClip()">Send to room</button>
<button class="ghost" onclick="copyClip()">Copy room clipboard</button><span class="muted" id="clipmsg"></span></div></div>
<div class="card" id="chatcard"><b>Peer chat</b><div id="chatlog"></div>
<div class="row" style="margin-top:8px"><input id="chatin" style="flex:1" placeholder="Message the room">
<button onclick="sendChat()">Send</button></div></div>
<div class="card" id="hubcard"><b>Room hub</b> <span class="muted" id="hubnote"></span>
<div class="row" style="margin-top:10px"><span>Accent</span><input type="color" id="accentPick" value="#58a6ff">
<span id="swatches"></span></div>
<div class="row" style="margin-top:10px"><span>Theme</span>
<select id="themeSel"><option value="dark">Dark</option><option value="light">Light</option></select>
<label><input type="checkbox" id="confettiChk" checked> Confetti on transfer complete</label></div>
<div class="row" style="margin-top:10px" id="renameRow"><span>Room name</span>
<input id="roomName" style="flex:1" maxlength="48"><button class="alt" onclick="renameRoom()">Rename room</button></div>
<p class="muted" id="hubmsg"></p></div>
<div class="card" id="pwacard"><b>App &amp; notifications</b>
<div class="row" style="margin-top:10px"><button class="alt" id="installBtn" style="display:none" onclick="installApp()">Install app</button>
<button class="ghost" onclick="installApp()">Add to Home Screen…</button>
<button id="pushBtn" onclick="togglePush()">Enable notifications</button>
<a href="/cert"><button class="ghost" type="button">HTTPS certificate</button></a></div>
<p class="muted" id="pwaMsg">Join the room first, then enable notifications. Install + push need HTTPS (host: :airbridge https on, cert at /cert) or localhost — plain HTTP on Wi-Fi cannot register the service worker. iPhone/iPad: Share → Add to Home Screen first (iOS 16.4+ for push; iOS cannot vibrate).</p></div>
</div></main>
<div id="preview"><div class="box"><div class="row"><b id="pvname"></b><span style="flex:1"></span>
<button class="ghost" onclick="closePv()">Close</button></div><div id="pvbody" style="margin-top:12px"></div></div></div>
<div id="palette"><div class="box"><input id="palInput" placeholder="Type a command… (Esc closes)">
<div id="palList" style="margin-top:8px;max-height:50vh;overflow:auto"></div></div></div>
<canvas id="conf"></canvas><div id="banner"></div>
<script>
let curPath='',view='grid',state=null,chatSeq=0,clipSeq=0,myName=localStorage.getItem('abname')||'';
let ws=null,wsRetry=2000,pollTimer=null,confettiOn=true,hubLocal=null;
try{hubLocal=JSON.parse(localStorage.getItem('abhub')||'null')}catch(e){}
const $=id=>document.getElementById(id);
function esc(s){const d=document.createElement('div');d.textContent=s;return d.innerHTML}
function fmtSize(n){if(n<1024)return n+' B';const u=['KB','MB','GB','TB'];let i=-1;do{n/=1024;i++}while(n>=1024&&i<3);return n.toFixed(1)+' '+u[i]}
async function api(path,opts){const r=await fetch(path,opts);if(r.status===401){showPin();throw new Error('auth')}return r}
function showPin(){$('pinpad').style.display='block';$('app').style.display='none';
 const q=new URLSearchParams(location.search);if(q.get('pin')){$('pin').value=q.get('pin');join()}}
async function join(){
 myName=$('devname').value||myName||navigator.platform||'Device';localStorage.setItem('abname',myName);
 const r=await fetch('/api/join',{method:'POST',headers:{'Content-Type':'application/json'},
  body:JSON.stringify({pin:$('pin').value,name:myName})});
 const j=await r.json().catch(()=>({}));
 if(r.ok){$('pinpad').style.display='none';$('app').style.display='block';refresh();loadFiles();connectWs();startPoll()}
 else $('pinmsg').textContent=j.error||('Join failed ('+r.status+')');
}
function applyHub(hub){
 const eff=(!state||!state.host)&&hubLocal?Object.assign({},hub,hubLocal):hub;
 if(!eff)return;
 document.documentElement.setAttribute('data-theme',eff.theme==='light'?'light':'dark');
 if(eff.accent){document.documentElement.style.setProperty('--accent',eff.accent);$('accentPick').value=eff.accent}
 $('themeSel').value=eff.theme==='light'?'light':'dark';
 confettiOn=eff.confetti!==false;$('confettiChk').checked=confettiOn;
}
async function saveHub(patch){
 if(state&&state.host){
  const r=await api('/api/hub',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(patch)});
  $('hubmsg').textContent=r.ok?'Saved for the whole room (web UI + flyout).':'Save failed — host browser only.';
  refresh();
 }else{
  hubLocal=Object.assign({},hubLocal||{},patch);localStorage.setItem('abhub',JSON.stringify(hubLocal));
  $('hubmsg').textContent='Applied on this device only. Open the room on the host PC to set it for everyone.';
  if(state)applyHub(state.hub);
 }
}
async function renameRoom(){
 const name=$('roomName').value.trim();if(!name)return;
 const r=await api('/api/hub',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({room:name})});
 $('hubmsg').textContent=r.ok?'Room renamed.':'Rename failed — host browser only.';refresh();
}
async function refresh(){
 try{const r=await api('/api/state');state=await r.json();
 $('room').textContent=state.room;document.title=state.room+' · AirBridge';
 $('meta').textContent=state.online+' online'+(state.capacity?' / '+state.capacity:'');
 $('battery').textContent=state.battery.pct>=0?('Host battery '+state.battery.pct+'%'+(state.battery.ac?' (charging)':'')):'Host on AC power';
 $('clipcard').style.display=state.clip?'block':'none';$('chatcard').style.display=state.chat?'block':'none';
 $('hubnote').textContent=state.host?'You are the host browser — changes persist room-wide.':'Accent/theme/confetti apply to this device; room rename is host-only.';
 $('renameRow').style.display=state.host?'flex':'none';
 if(document.activeElement!==$('roomName'))$('roomName').value=state.room;
 applyHub(state.hub);
 $('people').innerHTML=state.devices.map(d=>esc(d.name)+(d.me?' (you)':'')+(d.approved===false?' — waiting approval':'')+
  (d.me?'':' <button class="ghost" onclick="pingDev(\''+d.id+'\')">Ping</button>')+
  (state.host&&!d.me?' <button class="ghost" onclick="findDev(\''+d.id+'\')">Find</button>':'')+
  (state.host&&!d.me&&d.approved===false?' <button onclick="deviceAction(\''+d.id+'\',\'approve\')">Approve</button>':'')+
  (state.host&&!d.me?' <button class="danger" onclick="deviceAction(\''+d.id+'\',\'kick\')">Kick</button>':'')
 ).join('<br>')||'No one yet';
 if(state.chatSeq>chatSeq)loadChat();
 if(state.clipSeq>clipSeq){clipSeq=state.clipSeq;const cr=await api('/api/clip');const cj=await cr.json();
  if(cj.text!==undefined){$('clip').value=cj.text;$('clipmsg').textContent='From '+cj.from}}
 }catch(e){}
}
function appendChat(m){
 chatSeq=Math.max(chatSeq,m.seq);
 if(m.ping){beep();if(navigator.vibrate)navigator.vibrate([200,100,200]);
  $('chatlog').innerHTML+='<div><b>'+esc(m.from)+'</b> pinged '+(m.to?'you':'the room')+'</div>'}
 else $('chatlog').innerHTML+='<div><b>'+esc(m.from)+':</b> '+esc(m.text)+'</div>';
 $('chatlog').scrollTop=1e9;
}
async function loadChat(){const r=await api('/api/chat?since='+chatSeq);const j=await r.json();
 for(const m of j.msgs)appendChat(m)}
function beep(){try{const c=new (window.AudioContext||window.webkitAudioContext)();const o=c.createOscillator();
 o.frequency.value=880;o.connect(c.destination);o.start();o.stop(c.currentTime+0.25)}catch(e){}}
function banner(t){const b=$('banner');b.textContent=t;b.style.display='block';
 setTimeout(()=>b.style.display='none',6000)}
function confettiBurst(){
 if(!confettiOn)return;
 const cv=$('conf');cv.width=innerWidth;cv.height=innerHeight;cv.style.display='block';
 const ctx=cv.getContext('2d');const cols=['#58a6ff','#238636','#ff8c00','#db61a2','#a371f7','#f0f6fc'];
 const ps=[];for(let i=0;i<140;i++)ps.push({x:Math.random()*cv.width,y:-20-Math.random()*cv.height*0.4,
  vx:(Math.random()-0.5)*3,vy:2+Math.random()*4,s:5+Math.random()*6,c:cols[i%cols.length],r:Math.random()*Math.PI});
 const t0=performance.now();
 (function frame(t){ctx.clearRect(0,0,cv.width,cv.height);
  for(const p of ps){p.x+=p.vx;p.y+=p.vy;p.r+=0.08;ctx.save();ctx.translate(p.x,p.y);ctx.rotate(p.r);
   ctx.fillStyle=p.c;ctx.fillRect(-p.s/2,-p.s/2,p.s,p.s*0.6);ctx.restore()}
  if(t-t0<2600)requestAnimationFrame(frame);else{cv.style.display='none';ctx.clearRect(0,0,cv.width,cv.height)}
 })(t0);
}
// WebSocket push with automatic polling fallback.
function startPoll(){if(!pollTimer)pollTimer=setInterval(refresh,2000)}
function stopPoll(){if(pollTimer){clearInterval(pollTimer);pollTimer=null}}
function wsSend(obj){if(ws&&ws.readyState===1){ws.send(JSON.stringify(obj));return true}return false}
function connectWs(){
 if(ws&&(ws.readyState===0||ws.readyState===1))return;
 try{ws=new WebSocket((location.protocol==='https:'?'wss://':'ws://')+location.host+'/ws')}catch(e){startPoll();return}
 ws.onopen=()=>{wsRetry=2000;stopPoll();$('wsstate').textContent='· live (WebSocket)';refresh()};
 ws.onclose=()=>{ws=null;$('wsstate').textContent='· polling (reconnecting…)';startPoll();
  if($('app').style.display!=='none')setTimeout(connectWs,wsRetry),wsRetry=Math.min(15000,wsRetry*2)};
 ws.onerror=()=>{try{ws.close()}catch(e){}};
 ws.onmessage=e=>{let m;try{m=JSON.parse(e.data)}catch(err){return}
  if(m.type==='chat'||m.type==='ping'){if(m.seq>chatSeq)appendChat(m)}
  else if(m.type==='clip'){clipSeq=Math.max(clipSeq,m.seq);
   if(m.truncated){refresh()}else{$('clip').value=m.text;$('clipmsg').textContent='From '+m.from}}
  else if(m.type==='presence'||m.type==='state')refresh();
  else if(m.type==='vault')loadFiles();
  else if(m.type==='progress'){
   $('upmsg').textContent=(m.done?'Transfer complete: ':'Receiving ')+m.name+
    (m.total?' ('+Math.round(m.size*100/m.total)+'%)':'');
   if(m.done)loadFiles()}
  else if(m.type==='transfer'){loadFiles();
   if(state&&(m.from===state.me||m.from==='host'))confettiBurst()}
  else if(m.type==='findphone'){
   if(navigator.vibrate)navigator.vibrate([400,150,400,150,900]);
   beep();setTimeout(beep,350);setTimeout(beep,700);
   banner('📍 Find-my-phone: the host is ringing this device');notifyFind();
   const orig=document.title;let flip=false;
   const iv=setInterval(()=>{document.title=(flip=!flip)?'📍 FIND MY PHONE':orig},600);
   setTimeout(()=>{clearInterval(iv);document.title=orig},6000)}
 };
}
async function loadFiles(){
 const r=await api('/api/files?path='+encodeURIComponent(curPath));const j=await r.json();
 $('crumb').textContent='/'+curPath.replace(/\\/g,'/');
 const items=j.files;
 const cell=f=>{const ext=(f.name.split('.').pop()||'').toLowerCase();
  const img=['png','jpg','jpeg','gif','webp','bmp'].includes(ext)&&!f.dir;
  return '<div class="item"><label><input type="checkbox" class="sel" value="'+esc(f.rel)+'"> '+(f.dir?'📁 ':'')+esc(f.name)+'</label>'+
  (img?'<img src="/api/preview?path='+encodeURIComponent(f.rel)+'">':'')+
  '<div class="muted">'+(f.dir?'folder':fmtSize(f.size))+'</div><div class="row">'+
  (f.dir?'<button class="ghost" onclick="openDir(\''+esc(f.rel).replace(/'/g,"\\'")+'\')">Open</button>'
        :'<button class="ghost" onclick="preview(\''+esc(f.rel).replace(/'/g,"\\'")+'\')">Preview</button>'+
         '<a href="/api/download?path='+encodeURIComponent(f.rel)+'"><button>Download</button></a>')+
  '</div></div>'};
 $('grid').style.display=view==='grid'?'grid':'none';$('list').style.display=view==='list'?'block':'none';
 $('grid').innerHTML=items.map(cell).join('')||'<span class="muted">Vault is empty</span>';
 $('list').innerHTML=items.map(f=>'<div class="row" style="padding:6px 0;border-bottom:1px solid var(--border)">'+
  '<input type="checkbox" class="sel" value="'+esc(f.rel)+'"><span>'+(f.dir?'📁 ':'')+esc(f.name)+'</span>'+
  '<span class="muted">'+(f.dir?'':fmtSize(f.size))+'</span><span style="flex:1"></span>'+
  (f.dir?'<button class="ghost" onclick="openDir(\''+esc(f.rel).replace(/'/g,"\\'")+'\')">Open</button>'
        :'<a href="/api/download?path='+encodeURIComponent(f.rel)+'"><button>Download</button></a>')+'</div>').join('');
}
function toggleView(){view=view==='grid'?'list':'grid';$('viewbtn').textContent=view==='grid'?'List view':'Grid view';loadFiles()}
function openDir(p){curPath=p;loadFiles()}
function upDir(){const i=curPath.lastIndexOf('\\');curPath=i<0?'':curPath.slice(0,i);loadFiles()}
function selected(){return [...document.querySelectorAll('.sel:checked')].map(c=>c.value)}
async function bulkDel(){const s=selected();if(!s.length||!confirm('Delete '+s.length+' item(s) from vault?'))return;
 await api('/api/delete',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({paths:s})});loadFiles()}
async function bulkZip(){const s=selected();if(!s.length)return;
 const r=await api('/api/zip',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({paths:s})});
 const b=await r.blob();const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download='airbridge-vault.zip';a.click()}
function preview(rel){const ext=(rel.split('.').pop()||'').toLowerCase();const u='/api/preview?path='+encodeURIComponent(rel);
 $('pvname').textContent=rel;$('preview').style.display='block';
 if(['png','jpg','jpeg','gif','webp','bmp','svg'].includes(ext))$('pvbody').innerHTML='<img src="'+u+'">';
 else if(['mp4','webm','mov','m4v'].includes(ext))$('pvbody').innerHTML='<video controls autoplay src="'+u+'"></video>';
 else if(['mp3','wav','ogg','m4a'].includes(ext))$('pvbody').innerHTML='<audio controls autoplay src="'+u+'"></audio>';
 else if(ext==='pdf')$('pvbody').innerHTML='<iframe src="'+u+'"></iframe>';
 else fetch(u).then(r=>r.text()).then(t=>{$('pvbody').innerHTML='<pre>'+esc(t.slice(0,200000))+'</pre>'})}
function closePv(){$('preview').style.display='none';$('pvbody').innerHTML=''}
async function uploadOne(file,rel){
 const CH=4*1024*1024;let off=0;
 const sr=await api('/api/upload-size?path='+encodeURIComponent(curPath)+'&name='+encodeURIComponent(rel));
 const sj=await sr.json().catch(()=>({size:0}));off=sj.size||0;if(off>file.size)off=0;
 while(off<file.size||file.size===0){
  const chunk=file.slice(off,Math.min(file.size,off+CH));
  const r=await api('/api/upload-chunk?path='+encodeURIComponent(curPath)+'&name='+encodeURIComponent(rel)+
   '&offset='+off+'&total='+file.size,{method:'POST',body:chunk});
  const j=await r.json().catch(()=>({}));
  if(r.status===409){off=j.size||0;continue}
  if(!r.ok)throw new Error(j.error||'upload failed');
  off=j.size;$('prog').value=Math.round(off*100/Math.max(1,file.size));
  if(file.size===0)break;
 }
}
async function uploadList(list){
 if(state&&!state.uploads){$('upmsg').textContent='Uploads are turned off by the host';return}
 $('prog').style.display='block';
 for(const [file,rel] of list){$('upmsg').textContent='Uploading '+rel+' ('+fmtSize(file.size)+')';
  try{await uploadOne(file,rel)}catch(e){$('upmsg').textContent='Failed: '+rel+' — '+e.message;return}}
 $('upmsg').textContent='Upload complete';$('prog').style.display='none';loadFiles();confettiBurst();
}
function uploadSel(){
 const list=[];
 for(const f of $('files').files)list.push([f,f.name]);
 for(const f of $('folder').files)list.push([f,f.webkitRelativePath||f.name]);
 if(list.length)uploadList(list);
}
document.addEventListener('dragover',e=>e.preventDefault());
document.addEventListener('drop',async e=>{e.preventDefault();const list=[];
 const walk=async(entry,path)=>{if(entry.isFile){await new Promise(res=>entry.file(f=>{list.push([f,path+f.name]);res()}))}
  else if(entry.isDirectory){const rd=entry.createReader();
   const ents=await new Promise(res=>rd.readEntries(res));
   for(const en of ents)await walk(en,path+entry.name+'/')}};
 for(const it of e.dataTransfer.items){const en=it.webkitGetAsEntry&&it.webkitGetAsEntry();
  if(en)await walk(en,'');else{const f=it.getAsFile();if(f)list.push([f,f.name])}}
 if(list.length)uploadList(list)});
async function sendClip(){
 if(wsSend({type:'clip',text:$('clip').value})){$('clipmsg').textContent='Sent';return}
 await api('/api/clip',{method:'POST',headers:{'Content-Type':'application/json'},
 body:JSON.stringify({text:$('clip').value})});$('clipmsg').textContent='Sent'}
async function copyClip(){try{await navigator.clipboard.writeText($('clip').value);$('clipmsg').textContent='Copied'}catch(e){$('clip').select()}}
async function sendChat(){const t=$('chatin').value.trim();if(!t)return;$('chatin').value='';
 if(wsSend({type:'chat',text:t}))return;
 await api('/api/chat',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({text:t})});loadChat()}
async function pingDev(id){if(wsSend({type:'ping',to:id}))return;
 await api('/api/ping',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({to:id})})}
async function pingHost(){if(wsSend({type:'ping',to:'host'}))return;
 await api('/api/ping',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({to:'host'})})}
async function findDev(id){const r=await api('/api/findphone',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({to:id})});
 const j=await r.json().catch(()=>({}));
 banner(j.ws>0?'Ringing that device now':'No live connection — Web Push sent if subscribed, ping queued for its next poll')}
async function deviceAction(id,action){
 if(action==='kick'&&!confirm('Kick this device from the room?'))return;
 await api('/api/device',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({id:id,action:action})});
 refresh()}
// Ctrl+K command palette
let palActions=[],palSel=0;
function scrollToId(id){$(id).scrollIntoView({behavior:'smooth',block:'center'})}
function buildPalette(){
 palActions=[
  {label:'Upload files',fn:()=>$('files').click()},
  {label:'Upload folder',fn:()=>$('folder').click()},
  {label:'Clipboard sync',fn:()=>{scrollToId('clipcard');$('clip').focus()}},
  {label:'Peer chat',fn:()=>{scrollToId('chatcard');$('chatin').focus()}},
  {label:'Room settings (accent / theme / confetti / rename)',fn:()=>scrollToId('hubcard')},
  {label:'People — approve / kick / find list',fn:()=>scrollToId('people')},
  {label:'Refresh vault',fn:()=>loadFiles()},
  {label:'Ping host (chime)',fn:()=>pingHost()},
  {label:'Toggle light/dark theme',fn:()=>saveHub({theme:document.documentElement.getAttribute('data-theme')==='light'?'dark':'light'})},
  {label:'Install app / Add to Home Screen',fn:()=>installApp()},
  {label:'Enable push notifications',fn:()=>togglePush()},
  {label:'HTTPS certificate download',fn:()=>{location.href='/cert'}},
 ];
 if(state&&state.host)for(const d of state.devices){if(d.me)continue;
  if(d.approved===false)palActions.push({label:'Approve '+d.name,fn:()=>deviceAction(d.id,'approve')});
  palActions.push({label:'Find (ring) '+d.name,fn:()=>findDev(d.id)});
  palActions.push({label:'Kick '+d.name,fn:()=>deviceAction(d.id,'kick')});
 }
}
function renderPalette(){
 const q=$('palInput').value.toLowerCase();
 const list=palActions.filter(a=>a.label.toLowerCase().includes(q));
 palSel=Math.max(0,Math.min(palSel,list.length-1));
 $('palList').innerHTML=list.map((a,i)=>'<div class="palItem'+(i===palSel?' sel':'')+
  '" data-i="'+i+'">'+esc(a.label)+'</div>').join('')||'<div class="muted" style="padding:10px">No matching command</div>';
 [...$('palList').children].forEach((el,i)=>el.onclick=()=>{closePalette();list[i].fn()});
 $('palList')._list=list;
}
function openPalette(){buildPalette();palSel=0;$('palInput').value='';
 $('palette').style.display='block';renderPalette();$('palInput').focus()}
function closePalette(){$('palette').style.display='none'}
document.addEventListener('keydown',e=>{
 if((e.ctrlKey||e.metaKey)&&e.key.toLowerCase()==='k'){e.preventDefault();
  $('palette').style.display==='block'?closePalette():openPalette()}
 else if($('palette').style.display==='block'){
  const list=$('palList')._list||[];
  if(e.key==='Escape')closePalette();
  else if(e.key==='ArrowDown'){e.preventDefault();palSel=Math.min(list.length-1,palSel+1);renderPalette()}
  else if(e.key==='ArrowUp'){e.preventDefault();palSel=Math.max(0,palSel-1);renderPalette()}
  else if(e.key==='Enter'&&list[palSel]){const fn=list[palSel].fn;closePalette();fn()}
 }
});
$('palInput').addEventListener('input',()=>{palSel=0;renderPalette()});
$('palette').addEventListener('click',e=>{if(e.target.id==='palette')closePalette()});
$('accentPick').addEventListener('change',e=>saveHub({accent:e.target.value}));
$('themeSel').addEventListener('change',e=>saveHub({theme:e.target.value}));
$('confettiChk').addEventListener('change',e=>saveHub({confetti:e.target.checked}));
$('swatches').innerHTML=['#58a6ff','#ff8c00','#238636','#db61a2','#a371f7','#f85149']
 .map(c=>'<button class="swatch" style="background:'+c+'" title="'+c+'" onclick="saveHub({accent:\''+c+'\'})"></button>').join(' ');
$('chatin').addEventListener('keydown',e=>{if(e.key==='Enter')sendChat()});
let deferredInstall=null,swReg=null;
window.addEventListener('beforeinstallprompt',e=>{e.preventDefault();deferredInstall=e;
 $('installBtn').style.display='inline-block';$('pwaMsg').textContent='This room can be installed as an app.'});
async function installApp(){
 if(deferredInstall){deferredInstall.prompt();const c=await deferredInstall.userChoice;
  deferredInstall=null;$('installBtn').style.display='none';
  $('pwaMsg').textContent=c.outcome==='accepted'?'Installing…':'Install dismissed — browser menu → Install app / Add to Home Screen also works.'}
 else $('pwaMsg').textContent='Use the browser menu: Install app (Android/Chrome) or Share → Add to Home Screen (iPhone/iPad). Install + push need HTTPS (or localhost); plain HTTP on Wi-Fi cannot register the service worker.'}
function urlB64ToBytes(s){const pad='='.repeat((4-s.length%4)%4);
 const b=(s+pad).replace(/-/g,'+').replace(/_/g,'/');const raw=atob(b);
 const out=new Uint8Array(raw.length);for(let i=0;i<raw.length;i++)out[i]=raw.charCodeAt(i);return out}
async function registerPwa(){
 if(!('serviceWorker' in navigator)){$('pwaMsg').textContent='Service workers unsupported in this browser — install/push unavailable.';return}
 if(!window.isSecureContext){$('pwaMsg').textContent='Plain HTTP: install + push need HTTPS. On the host run :airbridge https on, install the cert from /cert, then open the https:// address.';return}
 try{swReg=await navigator.serviceWorker.register('/sw.js');
  const sub=await swReg.pushManager.getSubscription();
  $('pushBtn').textContent=sub?'Notifications on (tap to turn off)':'Enable notifications';
 }catch(e){$('pwaMsg').textContent='Service worker failed: '+e.message}}
async function togglePush(){
 try{
  if(!swReg)await registerPwa();
  if(!swReg)return;
  const existing=await swReg.pushManager.getSubscription();
  if(existing){
   await api('/api/push-unsubscribe',{method:'POST',headers:{'Content-Type':'application/json'},
    body:JSON.stringify({endpoint:existing.endpoint})});
   await existing.unsubscribe();
   $('pushBtn').textContent='Enable notifications';
   $('pwaMsg').textContent='Notifications off for this device.';return}
  const perm=await Notification.requestPermission();
  if(perm!=='granted'){$('pwaMsg').textContent='Notification permission not granted.';return}
  const kr=await api('/api/push-key');const kj=await kr.json();
  const sub=await swReg.pushManager.subscribe({userVisibleOnly:true,applicationServerKey:urlB64ToBytes(kj.key)});
  const r=await api('/api/push-subscribe',{method:'POST',headers:{'Content-Type':'application/json'},
   body:JSON.stringify(sub.toJSON())});
  $('pwaMsg').textContent=r.ok?'Notifications on — find-my-phone and pings will ring this device even with the tab closed.':'Subscribe failed ('+r.status+').';
  if(r.ok)$('pushBtn').textContent='Notifications on (tap to turn off)';
 }catch(e){$('pwaMsg').textContent='Push failed: '+e.message+' (join the room first; iOS: add to Home Screen first, 16.4+)'}}
async function notifyFind(){try{
 if(swReg&&Notification.permission==='granted')
  await swReg.showNotification('Find my phone',{body:'The host is ringing this device',
   tag:'findphone',icon:'/icon-192.png',vibrate:[400,150,400,150,900],renotify:true});
 }catch(e){}}
registerPwa();
(async()=>{const r=await fetch('/api/state');
 if(r.ok){$('app').style.display='block';refresh();loadFiles();connectWs()}
 else showPin();
 startPoll()})();
</script></body></html>)ABHTML");
}

// ---- server ----------------------------------------------------------------
static void AbSetHostClipboard(const std::wstring& text) {
    if (Ab478ServiceMode()) return;   // session-0 clipboard is not the user's
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (h) { void* p = GlobalLock(h); if (p) { memcpy(p, text.c_str(), bytes); GlobalUnlock(h); SetClipboardData(CF_UNICODETEXT, h); } }
    CloseClipboard();
}
static std::wstring AbGetHostClipboard() {
    std::wstring out;
    if (!OpenClipboard(nullptr)) return out;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) { const wchar_t* p = (const wchar_t*)GlobalLock(h); if (p) { out.assign(p, wcsnlen(p, 262144)); GlobalUnlock(h); } }
    CloseClipboard();
    return out;
}
static DWORD WINAPI AbClipPollThread(LPVOID) {
    while (AirBridgeRunning()) {
        Sleep(800);
        AbEnsureInit();
        bool on = false;
        EnterCriticalSection(&g_abCs); on = g_abSet.clipSync; LeaveCriticalSection(&g_abCs);
        if (!on) continue;
        std::wstring txt = AbGetHostClipboard();
        if (txt.empty() || txt.size() > 262144) continue;
        std::string u8 = StToUtf8(txt);
        std::string hash = AbHex(AbSha256Raw(u8));
        long long seq = 0;
        EnterCriticalSection(&g_abCs);
        if (AbClipHostShouldSync(g_abClipState, hash)) {
            g_abClipState.lastSentHash = hash;
            g_abClipText = u8; g_abClipFrom = "Host"; seq = ++g_abClipSeq;
        }
        LeaveCriticalSection(&g_abCs);
        if (seq) {
            bool trunc = u8.size() > 65536;
            Ab477Broadcast("{\"type\":\"clip\",\"seq\":" + std::to_string(seq) +
                           ",\"from\":\"Host\",\"truncated\":" + (trunc ? "true" : "false") +
                           ",\"text\":\"" + JsonEsc(trunc ? u8.substr(0, 65536) : u8) + "\"}");
        }
    }
    return 0;
}
struct AbConn { SOCKET s; std::string ip; void* tls = nullptr; };
static void AbCollectZipFiles(const std::wstring& abs, const std::wstring& rel,
                              std::vector<std::pair<std::wstring, std::string>>& out) {
    DWORD attr = GetFileAttributesW(abs.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return;
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) { out.push_back({ abs, StToUtf8(rel) }); return; }
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((abs + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        AbCollectZipFiles(abs + L"\\" + name, rel + L"\\" + name, out);
        if (out.size() >= 10000) break;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static void AbStreamZip(SOCKET s, const std::vector<std::pair<std::wstring, std::string>>& files) {
    std::string hdr = "HTTP/1.1 200 OK\r\nContent-Type: application/zip\r\n"
        "Content-Disposition: attachment; filename=\"airbridge-vault.zip\"\r\nConnection: close\r\n\r\n";
    AbSendAll(s, hdr.data(), hdr.size());
    struct Cent { std::string name; uint32_t crc; uint64_t size, off; };
    std::vector<Cent> cents; uint64_t off = 0;
    std::vector<char> buf(65536);
    for (auto& f : files) {
        // first pass CRC+size (streaming), second pass stream data: no whole-file RAM
        HANDLE fh = CreateFileW(f.first.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (fh == INVALID_HANDLE_VALUE) continue;
        uint32_t crc = 0; uint64_t size = 0; DWORD rd = 0;
        while (ReadFile(fh, buf.data(), (DWORD)buf.size(), &rd, nullptr) && rd > 0) {
            crc = UltraCrc32((const uint8_t*)buf.data(), rd, crc); size += rd;
        }
        std::string name = f.second;
        for (auto& c : name) if (c == '\\') c = '/';
        std::string lh = AbZipLocalHeader(name, crc, size);
        if (!AbSendAll(s, lh.data(), lh.size())) { CloseHandle(fh); return; }
        cents.push_back({ name, crc, size, off });
        off += lh.size();
        SetFilePointer(fh, 0, nullptr, FILE_BEGIN);
        uint64_t left = size;
        while (left > 0 && ReadFile(fh, buf.data(), (DWORD)(left > buf.size() ? buf.size() : left), &rd, nullptr) && rd > 0) {
            if (!AbSendAll(s, buf.data(), rd)) { CloseHandle(fh); return; }
            left -= rd; off += rd;
        }
        CloseHandle(fh);
    }
    uint64_t centStart = off;
    for (auto& c : cents) {
        std::string ch = AbZipCentralHeader(c.name, c.crc, c.size, c.off);
        AbSendAll(s, ch.data(), ch.size()); off += ch.size();
    }
    std::string eocd; eocd.resize(22);
    uint32_t sig = 0x06054b50u; memcpy(&eocd[0], &sig, 4);
    uint16_t n = (uint16_t)cents.size(); memcpy(&eocd[8], &n, 2); memcpy(&eocd[10], &n, 2);
    uint32_t cs = (uint32_t)(off - centStart), co = (uint32_t)centStart;
    memcpy(&eocd[12], &cs, 4); memcpy(&eocd[16], &co, 4);
    AbSendAll(s, eocd.data(), eocd.size());
}
static DWORD WINAPI AbConnThread(LPVOID lp) {
    AbConn* conn = (AbConn*)lp;
    SOCKET s = conn->s; std::string ip = conn->ip; void* tls = conn->tls; delete conn;
    g_abTlsCtx = tls;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    DWORD rto = 30000; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&rto, sizeof(rto));
    std::string head; char buf[8192]; size_t hdrEnd = std::string::npos;
    while (head.size() < 65536) {
        int r = AbRecv(s, buf, sizeof(buf)); if (r <= 0) break;
        head.append(buf, (size_t)r);
        hdrEnd = head.find("\r\n\r\n"); if (hdrEnd != std::string::npos) break;
    }
    if (hdrEnd == std::string::npos) {
        if (tls) Ab477TlsClose(tls);
        closesocket(s); CoUninitialize(); return 0;
    }
    std::string firstLine = head.substr(0, head.find("\r\n"));
    std::string method, target;
    { size_t sp1 = firstLine.find(' '), sp2 = firstLine.find(' ', sp1 + 1);
      method = firstLine.substr(0, sp1);
      target = sp1 == std::string::npos ? "" : firstLine.substr(sp1 + 1, sp2 - sp1 - 1); }
    std::string path = target.substr(0, target.find('?'));
    long long contentLen = _atoi64(AbHeaderVal(head, "content-length").c_str());
    std::string body0 = head.size() > hdrEnd + 4 ? head.substr(hdrEnd + 4) : "";
    auto readBody = [&](long long cap) -> std::string {
        std::string body = body0;
        while ((long long)body.size() < contentLen && (long long)body.size() < cap) {
            int r = AbRecv(s, buf, sizeof(buf)); if (r <= 0) break;
            body.append(buf, (size_t)r);
        }
        if ((long long)body.size() > contentLen) body.resize((size_t)contentLen);
        return body;
    };
    bool isHost = (ip == "127.0.0.1");
    {   // Chrome extension fetch: echo its origin for CORS (preflight in 4.78 routes)
        std::string origin = AbHeaderVal(head, "origin");
        g_ab478CorsOrigin = (origin.compare(0, 19, "chrome-extension://") == 0 ||
                             origin.compare(0, 16, "moz-extension://") == 0) ? origin : "";
    }
    // auth from session cookie
    std::string cookieHdr = AbHeaderVal(head, "cookie");
    std::string devId; bool authed = isHost;
    if (!isHost) {
        size_t cp = cookieHdr.find("ab=");
        if (cp != std::string::npos) {
            std::string val = cookieHdr.substr(cp + 3);
            size_t semi = val.find(';'); if (semi != std::string::npos) val = val.substr(0, semi);
            AbEnsureInit();
            if (AbSessionVerify(g_abSecret, val, (long long)time(nullptr), devId)) {
                EnterCriticalSection(&g_abCs);
                auto it = g_abDevices.find(devId);
                if (it != g_abDevices.end() && !it->second.kicked && it->second.approved) {
                    authed = true; it->second.lastSeen = GetTickCount64(); it->second.ip = ip;
                }
                LeaveCriticalSection(&g_abCs);
            }
        }
    }
    if (!authed) {   // 4.78: extension bearer token (paired via /api/ext-pair)
        std::string extDev;
        if (Ab481ExtAuth(head, ip, extDev)) { authed = true; devId = extDev; }   // 4.81 persistent + legacy
    }
    auto needAuth = [&]() -> bool {
        if (authed) return true;
        AbJson(s, 401, "{\"error\":\"join required\"}"); return false;
    };
    AbEnsureInit();
    if (Ab481HandleRoute(s, method, path, target, head, ip, isHost, authed, devId, readBody)) {   // 4.81 ext-tokens
        if (tls) Ab477TlsClose(tls);
        closesocket(s);
        CoUninitialize();
        return 0;
    }
    if (Ab478HandleRoute(s, method, path, target, head, ip, isHost, authed, devId, readBody)) {
        if (tls) Ab477TlsClose(tls);
        closesocket(s);
        CoUninitialize();
        return 0;
    }
    if (method == "GET" && path == "/ws") {
        // WebSocket push channel: same session-cookie auth as the API.
        // On success the upgrade owns (and closes) socket + TLS context.
        if (needAuth() && Ab477WsUpgrade(s, head, devId, isHost, body0)) {
            CoUninitialize();
            return 0;
        }
        if (tls) Ab477TlsClose(tls);
        closesocket(s);
        CoUninitialize();
        return 0;
    }
    if (method == "GET" && (path == "/" || path == "/index.html")) {
        AbRespond(s, 200, "text/html; charset=utf-8", AbWebUiHtml());
    } else if (method == "POST" && path == "/api/join") {
        std::string body = readBody(65536);
        std::string pin = AbJsonGetStr(body, "pin");
        std::string name = AbJsonGetStr(body, "name");
        if (name.empty()) name = "Device";
        if (name.size() > 48) name.resize(48);
        EnterCriticalSection(&g_abCs);
        bool pinOk = g_abSet.pin.empty() || AbConstTimeEq(pin, StToUtf8(g_abSet.pin));
        int verdict = AbPinAttempt(g_abPinRates[ip], pinOk, GetTickCount64());
        if (verdict < 0) { LeaveCriticalSection(&g_abCs); AbJson(s, 429, "{\"error\":\"Too many PIN attempts — wait and retry\"}"); }
        else if (verdict == 0) { LeaveCriticalSection(&g_abCs); AbJson(s, 401, "{\"error\":\"Wrong PIN\"}"); }
        else {
            std::string id = AbRandomHex(8);
            bool approved = !g_abSet.whitelist || isHost;
            AbAdmit admit = AbRoomAdmit(g_abSet.capacity, AbOnlineCountLocked(), g_abSet.whitelist, approved, false, false);
            if (admit == AB_ADMIT_FULL) { LeaveCriticalSection(&g_abCs); AbJson(s, 403, "{\"error\":\"Room is full\"}"); }
            else {
                AbDevice d; d.id = id; d.name = name; d.ip = ip; d.approved = approved; d.lastSeen = GetTickCount64();
                g_abDevices[id] = d;
                long long exp = (long long)time(nullptr) + 12 * 3600;
                std::string cookie = AbSessionMake(g_abSecret, id, exp);
                LeaveCriticalSection(&g_abCs);
                std::string extra = "Set-Cookie: ab=" + cookie + "; HttpOnly; SameSite=Strict; Path=/; Max-Age=43200\r\n";
                Ab477PresenceChanged();
                if (admit == AB_ADMIT_PENDING)
                    AbJson(s, 403, "{\"error\":\"Waiting for host approval — ask the host to run :airbridge approve " + JsonEsc(name) + "\"}", extra);
                else AbJson(s, 200, "{\"ok\":true,\"id\":\"" + id + "\"}", extra);
            }
        }
    } else if (method == "GET" && path == "/api/state") {
        if (needAuth()) {
            // 4.82.1: compute extra (which may acquire g_ab481Cs) BEFORE g_abCs to preserve g_ab481Cs -> g_abCs lock order
            std::string extra = Ab477StateJsonExtra(isHost, devId);
            EnterCriticalSection(&g_abCs);
            std::string devs;
            ULONGLONG now = GetTickCount64();
            for (auto& kv : g_abDevices) {
                if (kv.second.kicked) continue;
                if (!kv.second.approved && !isHost) continue;   // pending list is host-only
                if (kv.second.approved && now - kv.second.lastSeen >= 30000) continue;
                if (!devs.empty()) devs += ",";
                devs += "{\"id\":\"" + kv.second.id + "\",\"name\":\"" + JsonEsc(kv.second.name) +
                        "\",\"me\":" + std::string(kv.second.id == devId ? "true" : "false") +
                        ",\"approved\":" + std::string(kv.second.approved ? "true" : "false") + "}";
            }
            std::string j = "{\"room\":\"" + JsonEsc(StToUtf8(g_abSet.room)) + "\",\"online\":" +
                std::to_string(AbOnlineCountLocked()) + ",\"capacity\":" + std::to_string(g_abSet.capacity) +
                ",\"uploads\":" + std::string(g_abSet.uploads ? "true" : "false") +
                ",\"clip\":" + std::string(g_abSet.clipSync ? "true" : "false") +
                ",\"chat\":" + std::string(g_abSet.chat ? "true" : "false") +
                ",\"battery\":" + AbBatteryJson() + ",\"chatSeq\":" + std::to_string(g_abChatSeq) +
                ",\"clipSeq\":" + std::to_string(g_abClipSeq) + ",\"devices\":[" + devs + "]" +
                extra + "}";
            LeaveCriticalSection(&g_abCs);
            AbJson(s, 200, j);
        }
    } else if (method == "GET" && path == "/api/files") {
        if (needAuth()) {
            std::wstring rel = StFromUtf8(AbQueryParam(target, "path"));
            std::wstring abs;
            if (!AbVaultResolve(AbVaultDir(), rel, abs)) AbJson(s, 400, "{\"error\":\"bad path\"}");
            else {
                std::vector<AbVaultEntry> entries; AbListVault(abs, rel, entries);
                std::string j = "{\"files\":[";
                for (size_t i = 0; i < entries.size(); ++i) {
                    if (i) j += ",";
                    j += "{\"name\":\"" + JsonEsc(StToUtf8(entries[i].name)) + "\",\"rel\":\"" +
                         JsonEsc(StToUtf8(entries[i].rel)) + "\",\"dir\":" + (entries[i].dir ? "true" : "false") +
                         ",\"size\":" + std::to_string(entries[i].size) + ",\"mtime\":" + std::to_string(entries[i].mtime) + "}";
                }
                AbJson(s, 200, j + "]}");
            }
        }
    } else if (method == "GET" && (path == "/api/download" || path == "/api/preview")) {
        if (needAuth()) {
            std::wstring rel = StFromUtf8(AbQueryParam(target, "path"));
            std::wstring abs;
            if (rel.empty() || !AbVaultResolve(AbVaultDir(), rel, abs)) AbJson(s, 400, "{\"error\":\"bad path\"}");
            else AbSendFile(s, abs, path == "/api/download", AbHeaderVal(head, "range"));
        }
    } else if (method == "GET" && path == "/api/upload-size") {
        if (needAuth()) {
            std::wstring rel = StFromUtf8(AbQueryParam(target, "path"));
            std::wstring name = StFromUtf8(AbQueryParam(target, "name"));
            std::wstring dirAbs, fileAbs;
            long long sz = 0;
            if (AbVaultResolve(AbVaultDir(), rel, dirAbs) && AbVaultResolve(dirAbs, name, fileAbs)) {
                WIN32_FILE_ATTRIBUTE_DATA fad = {};
                if (GetFileAttributesExW((fileAbs + L".part").c_str(), GetFileExInfoStandard, &fad))
                    sz = ((long long)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
            }
            AbJson(s, 200, "{\"size\":" + std::to_string(sz) + "}");
        }
    } else if (method == "POST" && path == "/api/upload-chunk") {
        if (needAuth()) {
            bool uploadsOn; EnterCriticalSection(&g_abCs); uploadsOn = g_abSet.uploads; LeaveCriticalSection(&g_abCs);
            if (!uploadsOn && !isHost) AbJson(s, 403, "{\"error\":\"uploads off\"}");
            else {
                std::wstring rel = StFromUtf8(AbQueryParam(target, "path"));
                std::wstring name = StFromUtf8(AbQueryParam(target, "name"));
                long long offset = _atoi64(AbQueryParam(target, "offset").c_str());
                long long total = _atoi64(AbQueryParam(target, "total").c_str());
                std::wstring dirAbs, fileAbs;
                if (name.empty() || !AbVaultResolve(AbVaultDir(), rel, dirAbs) || !AbVaultResolve(dirAbs, name, fileAbs))
                    AbJson(s, 400, "{\"error\":\"bad path\"}");
                else {
                    AbEnsureParentDirs(fileAbs);
                    std::wstring part = fileAbs + L".part";
                    long long cur = 0;
                    WIN32_FILE_ATTRIBUTE_DATA fad = {};
                    if (GetFileAttributesExW(part.c_str(), GetFileExInfoStandard, &fad))
                        cur = ((long long)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
                    if (offset != cur) {
                        // drain body so client sees clean response
                        readBody(64LL << 20);
                        AbJson(s, 409, "{\"error\":\"offset mismatch\",\"size\":" + std::to_string(cur) + "}");
                    } else {
                        HANDLE f = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                        if (f == INVALID_HANDLE_VALUE) { readBody(64LL << 20); AbJson(s, 500, "{\"error\":\"cannot write\"}"); }
                        else {
                            LARGE_INTEGER li; li.QuadPart = cur; SetFilePointerEx(f, li, nullptr, FILE_BEGIN);
                            long long wrote = 0;
                            if (!body0.empty()) { DWORD w = 0; WriteFile(f, body0.data(), (DWORD)body0.size(), &w, nullptr); wrote += w; }
                            std::vector<char> ub(65536);
                            while (wrote < contentLen) {
                                int r = AbRecv(s, ub.data(), (int)ub.size()); if (r <= 0) break;
                                DWORD w = 0; WriteFile(f, ub.data(), (DWORD)r, &w, nullptr); wrote += w;
                            }
                            CloseHandle(f);
                            long long newSize = cur + wrote;
                            bool done = (newSize >= total);
                            Ab477Broadcast("{\"type\":\"progress\",\"name\":\"" +
                                JsonEsc(StToUtf8(FileNameOf(fileAbs))) + "\",\"size\":" +
                                std::to_string(newSize) + ",\"total\":" + std::to_string(total) +
                                ",\"done\":" + (done ? "true" : "false") + ",\"from\":\"" +
                                JsonEsc(devId.empty() ? "host" : devId) + "\"}");
                            if (done) {
                                std::wstring dst = AbUniquePath(fileAbs);
                                if (!MoveFileW(part.c_str(), dst.c_str())) { DeleteFileW(dst.c_str()); MoveFileW(part.c_str(), dst.c_str()); }
                                if (!Ab478ServiceMode()) DropRelayOnReceive(L"AirBridge", dst);
                                Ab477OnTransferComplete(FileNameOf(dst), devId, true);
                            }
                            AbJson(s, 200, "{\"ok\":true,\"size\":" + std::to_string(newSize) + ",\"done\":" + (done ? "true" : "false") + "}");
                        }
                    }
                }
            }
        }
    } else if (method == "POST" && path == "/api/delete") {
        if (needAuth()) {
            std::string body = readBody(1 << 20);
            auto paths = AbJsonGetStrArray(body, "paths");
            int deleted = 0;
            for (auto& p : paths) {
                std::wstring abs;
                if (p.empty() || !AbVaultResolve(AbVaultDir(), StFromUtf8(p), abs)) continue;
                if (abs == AbVaultDir()) continue;
                if (Ab478ServiceMode()) {
                    // No shell recycle bin in session 0: direct delete.
                    if (Ab478DeletePath(abs)) deleted++;
                } else {
                    std::wstring dbl = abs; dbl.push_back(L'\0');
                    SHFILEOPSTRUCTW op = {}; op.wFunc = FO_DELETE; op.pFrom = dbl.c_str();
                    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
                    if (SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted) deleted++;
                }
            }
            if (deleted) Ab477Broadcast("{\"type\":\"vault\"}");
            AbJson(s, 200, "{\"ok\":true,\"deleted\":" + std::to_string(deleted) + "}");
        }
    } else if (method == "POST" && path == "/api/zip") {
        if (needAuth()) {
            std::string body = readBody(1 << 20);
            auto paths = AbJsonGetStrArray(body, "paths");
            std::vector<std::pair<std::wstring, std::string>> files;
            for (auto& p : paths) {
                std::wstring abs;
                if (!p.empty() && AbVaultResolve(AbVaultDir(), StFromUtf8(p), abs))
                    AbCollectZipFiles(abs, FileNameOf(abs), files);
            }
            AbStreamZip(s, files);
        }
    } else if (method == "POST" && path == "/api/reveal") {
        if (!isHost || Ab478ServiceMode()) AbJson(s, 403, "{\"error\":\"host only\"}");
        else {
            std::string body = readBody(65536);
            std::wstring abs;
            if (AbVaultResolve(AbVaultDir(), StFromUtf8(AbJsonGetStr(body, "path")), abs)) {
                std::wstring arg = L"/select,\"" + abs + L"\"";
                ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
                AbJson(s, 200, "{\"ok\":true}");
            } else AbJson(s, 400, "{\"error\":\"bad path\"}");
        }
    } else if (method == "GET" && path == "/api/clip") {
        if (needAuth()) {
            EnterCriticalSection(&g_abCs);
            std::string j = "{\"seq\":" + std::to_string(g_abClipSeq) + ",\"from\":\"" + JsonEsc(g_abClipFrom) +
                            "\",\"text\":\"" + JsonEsc(g_abClipText) + "\"}";
            LeaveCriticalSection(&g_abCs);
            AbJson(s, 200, j);
        }
    } else if (method == "POST" && path == "/api/clip") {
        if (needAuth()) {
            bool on; EnterCriticalSection(&g_abCs); on = g_abSet.clipSync; LeaveCriticalSection(&g_abCs);
            std::string body = readBody(1 << 20);
            if (!on && !isHost) AbJson(s, 403, "{\"error\":\"clipboard sync off\"}");
            else {
                std::string text = AbJsonGetStr(body, "text");
                std::string hash = AbHex(AbSha256Raw(text));
                std::string from = "Host"; long long seq = 0;
                EnterCriticalSection(&g_abCs);
                auto it = g_abDevices.find(devId); if (it != g_abDevices.end()) from = it->second.name;
                bool apply = AbClipPeerShouldApply(g_abClipState, hash);
                if (apply) {
                    g_abClipState.lastAppliedHash = hash;
                    g_abClipText = text; g_abClipFrom = from; seq = ++g_abClipSeq;
                }
                LeaveCriticalSection(&g_abCs);
                if (apply && !isHost) AbSetHostClipboard(StFromUtf8(text));
                if (apply) {
                    bool trunc = text.size() > 65536;
                    Ab477Broadcast("{\"type\":\"clip\",\"seq\":" + std::to_string(seq) +
                                   ",\"from\":\"" + JsonEsc(from) + "\",\"truncated\":" +
                                   (trunc ? "true" : "false") + ",\"text\":\"" +
                                   JsonEsc(trunc ? text.substr(0, 65536) : text) + "\"}");
                }
                AbJson(s, 200, "{\"ok\":true}");
            }
        }
    } else if (method == "GET" && path == "/api/chat") {
        if (needAuth()) {
            long long since = _atoi64(AbQueryParam(target, "since").c_str());
            EnterCriticalSection(&g_abCs);
            std::string j = "{\"msgs\":[";
            bool first = true;
            for (auto& m : g_abChat) {
                if (m.seq <= since) continue;
                if (!m.to.empty() && m.to != devId && m.from != devId) continue;
                if (!first) j += ","; first = false;
                std::string fromName = m.from;
                auto it = g_abDevices.find(m.from); if (it != g_abDevices.end()) fromName = it->second.name;
                j += "{\"seq\":" + std::to_string(m.seq) + ",\"from\":\"" + JsonEsc(fromName) +
                     "\",\"to\":\"" + JsonEsc(m.to) + "\",\"ping\":" + (m.ping ? "true" : "false") +
                     ",\"text\":\"" + JsonEsc(m.text) + "\"}";
            }
            LeaveCriticalSection(&g_abCs);
            AbJson(s, 200, j + "]}");
        }
    } else if (method == "POST" && (path == "/api/chat" || path == "/api/ping")) {
        if (needAuth()) {
            bool on; EnterCriticalSection(&g_abCs); on = g_abSet.chat; LeaveCriticalSection(&g_abCs);
            std::string body = readBody(65536);
            if (!on && !isHost) AbJson(s, 403, "{\"error\":\"chat off\"}");
            else {
                std::string text = AbJsonGetStr(body, "text");
                std::string to = AbJsonGetStr(body, "to");
                bool ping = (path == "/api/ping");
                EnterCriticalSection(&g_abCs);
                AbChatMsg m; m.seq = ++g_abChatSeq; m.from = devId; m.to = to; m.text = text; m.ping = ping;
                g_abChat.push_back(m);
                if (g_abChat.size() > 200) g_abChat.erase(g_abChat.begin(), g_abChat.begin() + (g_abChat.size() - 200));
                std::string fromName = "Host";
                auto it = g_abDevices.find(devId); if (it != g_abDevices.end()) fromName = it->second.name;
                long long seq = m.seq;
                LeaveCriticalSection(&g_abCs);
                if (ping && to == "host") {
                    if (!Ab478ServiceMode()) { Beep(880, 220); Beep(1174, 260); }
                    AbTip(L"AirBridge ping", StFromUtf8(fromName) + L" pinged this PC.", 0, false, nullptr, 0, nullptr);
                }
                {
                    std::string ev = std::string("{\"type\":\"") + (ping ? "ping" : "chat") +
                        "\",\"seq\":" + std::to_string(seq) + ",\"from\":\"" + JsonEsc(fromName) +
                        "\",\"to\":\"" + JsonEsc(to) + "\",\"ping\":" + (ping ? "true" : "false") +
                        ",\"text\":\"" + JsonEsc(text) + "\"}";
                    Ab477Broadcast(ev, to);
                    if (!to.empty() && to != devId)
                        Ab477Broadcast(ev, devId.empty() ? "host" : devId);
                }
                if (ping && !to.empty() && to != "host")
                    Ab478PushToDevice(to, "AirBridge ping", fromName + " pinged you", false);
                AbJson(s, 200, "{\"ok\":true}");
            }
        }
    } else if (method == "POST" && path == "/api/share") {
        if (needAuth()) {
            std::string body = readBody(65536);
            std::string rel = AbJsonGetStr(body, "path");
            std::string to = AbJsonGetStr(body, "to");
            int quota = JsonGetInt(body, "quota", 1); if (quota < 1) quota = 1; if (quota > 100) quota = 100;
            int expiryMin = JsonGetInt(body, "expiryMin", 60); if (expiryMin < 1) expiryMin = 1;
            std::wstring abs;
            if (rel.empty() || !AbVaultResolve(AbVaultDir(), StFromUtf8(rel), abs)) AbJson(s, 400, "{\"error\":\"bad path\"}");
            else {
                AbShareRec rec; rec.token = AbRandomHex(12); rec.rel = rel; rec.toDev = to;
                rec.quota = quota; rec.expiry = (long long)time(nullptr) + (long long)expiryMin * 60;
                EnterCriticalSection(&g_abCs); g_abShares.push_back(rec); LeaveCriticalSection(&g_abCs);
                AbJson(s, 200, "{\"ok\":true,\"url\":\"/api/shared?token=" + rec.token + "\"}");
            }
        }
    } else if (method == "GET" && path == "/api/shared") {
        if (needAuth()) {
            std::string tok = AbQueryParam(target, "token");
            std::string rel; bool ok = false;
            EnterCriticalSection(&g_abCs);
            for (auto& rec : g_abShares) {
                if (!AbConstTimeEq(rec.token, tok)) continue;
                if (rec.expiry < (long long)time(nullptr) || rec.quota <= 0) break;
                if (!rec.toDev.empty() && rec.toDev != devId && !isHost) break;
                rec.quota--; rel = rec.rel; ok = true; break;
            }
            LeaveCriticalSection(&g_abCs);
            std::wstring abs;
            if (ok && AbVaultResolve(AbVaultDir(), StFromUtf8(rel), abs))
                AbSendFile(s, abs, true, AbHeaderVal(head, "range"));
            else AbJson(s, 403, "{\"error\":\"share expired or quota used\"}");
        }
    } else if (method == "POST" && path == "/api/hub") {
        // Hub customization (accent/theme/confetti/room rename): host browser
        // only, persisted room-wide. Guests apply locally in their browser.
        if (!isHost) AbJson(s, 403, "{\"error\":\"host only\"}");
        else {
            std::string body = readBody(65536);
            std::string accent = AbJsonGetStr(body, "accent");
            std::string theme = AbJsonGetStr(body, "theme");
            std::string room = AbJsonGetStr(body, "room");
            int confetti = -1;
            if (body.find("\"confetti\":true") != std::string::npos) confetti = 1;
            else if (body.find("\"confetti\":false") != std::string::npos) confetti = 0;
            bool ok = Ab477SetHub(accent, theme, confetti);
            if (ok && !room.empty()) {
                EnterCriticalSection(&g_abCs);
                g_abSet.room = StFromUtf8(room).substr(0, 48);
                LeaveCriticalSection(&g_abCs);
                AbSaveSettings();
            }
            if (ok) Ab477Broadcast("{\"type\":\"state\"}");
            AbJson(s, ok ? 200 : 400, ok ? "{\"ok\":true}" : "{\"error\":\"bad hub settings\"}");
        }
    } else if (method == "POST" && path == "/api/device") {
        if (!isHost) AbJson(s, 403, "{\"error\":\"host only\"}");
        else {
            std::string body = readBody(65536);
            std::string id = AbJsonGetStr(body, "id");
            std::string action = AbJsonGetStr(body, "action");
            bool hit = false;
            EnterCriticalSection(&g_abCs);
            auto it = g_abDevices.find(id);
            if (it != g_abDevices.end()) {
                if (action == "approve") { it->second.approved = true; it->second.kicked = false; hit = true; }
                else if (action == "kick") { it->second.kicked = true; hit = true; }
            }
            LeaveCriticalSection(&g_abCs);
            if (hit && action == "approve") Ab481OnDeviceApproved(id);   // 4.81.0
            if (hit && action == "kick") { Ab481OnDeviceKicked(id); Ab477CloseDevice(id); }
            if (hit) { Ab477PresenceChanged(); Ab477Broadcast("{\"type\":\"state\"}"); }
            AbJson(s, hit ? 200 : 404, hit ? "{\"ok\":true}" : "{\"error\":\"no such device\"}");
        }
    } else if (method == "POST" && path == "/api/findphone") {
        if (!isHost) AbJson(s, 403, "{\"error\":\"host only\"}");
        else {
            std::string body = readBody(65536);
            int sent = Ab477FindPhone(AbJsonGetStr(body, "to"));
            if (sent < 0) AbJson(s, 404, "{\"error\":\"no such device\"}");
            else AbJson(s, 200, "{\"ok\":true,\"ws\":" + std::to_string(sent) + "}");
        }
    } else if (method == "POST" && path == "/api/leave") {
        Ab481OnDeviceLeave(devId);   // 4.81.0 unpair must not resurrect
        EnterCriticalSection(&g_abCs); g_abDevices.erase(devId); LeaveCriticalSection(&g_abCs);
        Ab477CloseDevice(devId);
        Ab477PresenceChanged();
        AbJson(s, 200, "{\"ok\":true}");
    } else {
        AbJson(s, 404, "{\"error\":\"not found\"}");
    }
    if (tls) Ab477TlsClose(tls);
    closesocket(s);
    CoUninitialize();
    return 0;
}
static DWORD WINAPI AbServerThread(LPVOID) {
    WSADATA wd = {};
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) { InterlockedExchange(&g_abRunning, 0); return 0; }
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) { WSACleanup(); InterlockedExchange(&g_abRunning, 0); return 0; }
    int opt = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
    sockaddr_in addr = {}; addr.sin_family = AF_INET; addr.sin_addr.s_addr = INADDR_ANY; addr.sin_port = htons(8974);
    if (bind(ls, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR || listen(ls, 16) == SOCKET_ERROR) {
        closesocket(ls); WSACleanup(); InterlockedExchange(&g_abRunning, 0);
        AbTip(L"AirBridge", L"Could not bind port 8974 (web drop may be running). Try :airbridge on again.", 0, false, nullptr, 0, nullptr);
        return 0;
    }
    while (AirBridgeRunning()) {
        fd_set rf; FD_ZERO(&rf); FD_SET(ls, &rf);
        timeval tv = { 1, 0 };
        if (select(0, &rf, nullptr, nullptr, &tv) <= 0) continue;
        sockaddr_in from = {}; int flen = sizeof(from);
        SOCKET cs = accept(ls, (sockaddr*)&from, &flen);
        if (cs == INVALID_SOCKET) continue;
        char ipbuf[64] = {}; inet_ntop(AF_INET, &from.sin_addr, ipbuf, sizeof(ipbuf));
        if (!AbIsPrivateIp(ipbuf)) { closesocket(cs); continue; }   // LAN only
        AbConn* conn = new AbConn{ cs, ipbuf };
        HANDLE th = CreateThread(nullptr, 0, AbConnThread, conn, 0, nullptr);
        if (th) CloseHandle(th); else { closesocket(cs); delete conn; }
    }
    closesocket(ls); WSACleanup();
    return 0;
}
static DWORD WINAPI AbHotEdgeThread(LPVOID);
static volatile LONG g_abHotEdgeRunning = 0;
static void AirBridgeStart() {
    AbEnsureInit();
    AbVaultDir();
    // take over :8974 from the single-file web drop server
    InterlockedExchange(&g_shareRunning, 0);
    if (InterlockedCompareExchange(&g_abRunning, 1, 0) == 0) {
        HANDLE t1 = CreateThread(nullptr, 0, AbServerThread, nullptr, 0, nullptr); if (t1) CloseHandle(t1);
        if (!Ab478ServiceMode()) {   // host clipboard sync needs the interactive session
            HANDLE t2 = CreateThread(nullptr, 0, AbClipPollThread, nullptr, 0, nullptr); if (t2) CloseHandle(t2);
        }
    }
    if (!Ab478ServiceMode() && InterlockedCompareExchange(&g_abHotEdgeRunning, 1, 0) == 0) {
        HANDLE t3 = CreateThread(nullptr, 0, AbHotEdgeThread, nullptr, 0, nullptr);
        if (t3) CloseHandle(t3); else InterlockedExchange(&g_abHotEdgeRunning, 0);
    }
    if (!Ab478ServiceMode()) LocalSendStart();   // discovery/flyout peers are UI-session features
    Ab477OnServerStart();
}
static void AirBridgeStop() {
    InterlockedExchange(&g_abRunning, 0);
    Ab477OnServerStop();
    EnterCriticalSection(&g_abCs); g_abDevices.clear(); LeaveCriticalSection(&g_abCs);
}
static std::wstring AirBridgeShareFile(const std::wstring& filePath) {
    AbEnsureInit();
    if (!filePath.empty()) {
        int copied = 0;
        AbCopyRecursive(filePath, AbVaultDir(), copied);
        if (copied) Ab477Broadcast("{\"type\":\"vault\"}");
    }
    std::wstring url = AbRoomUrl();
    ShowQrCard(L"AirBridge: " + g_abSet.room,
               filePath.empty() ? L"Scan to join the room on Wi-Fi" : (L"Shared " + FileNameOf(filePath) + L" to the room vault"),
               url);
    return url;
}

// ---- drag-and-drop flyout (Dynamic Island style) ---------------------------
static HWND g_abFlyWnd = nullptr;
static int g_abFlyHover = -2;               // -2 none, -1 vault, >=0 peer index
static std::vector<DropPeer> g_abFlyPeers;
static ULONGLONG g_abFlyShownAt = 0;
static const int AB_FLY_W = 560, AB_FLY_H = 168;
static RECT AbFlyZoneRect(int zone) {       // zone -1 vault, >=0 peer chip
    if (zone == -1) return { 16, 108, AB_FLY_W - 16, AB_FLY_H - 14 };
    int chipW = 124, gap = 8, x = 16 + zone * (chipW + gap);
    return { x, 52, x + chipW, 100 };
}
static int AbFlyHitTest(POINT pt) {         // client coords
    RECT v = AbFlyZoneRect(-1);
    if (PtInRect(&v, pt)) return -1;
    for (int i = 0; i < (int)g_abFlyPeers.size() && i < 4; ++i) {
        RECT r = AbFlyZoneRect(i);
        if (PtInRect(&r, pt)) return i;
    }
    return -2;
}
struct AbVaultCopyJob { std::vector<std::wstring> files; };
static DWORD WINAPI AbVaultCopyThread(LPVOID lp) {
    AbVaultCopyJob* job = (AbVaultCopyJob*)lp;
    int copied = 0;
    for (auto& f : job->files) AbCopyRecursive(f, AbVaultDir(), copied);
    delete job;
    if (copied) Ab477OnTransferComplete(L"Vault drop", "host", false);
    AbTip(L"AirBridge vault", std::to_wstring(copied) + L" file(s) shared with the room" +
            (AirBridgeRunning() ? L"." : L". Server is off — :airbridge on to let devices in."),
            0, false, nullptr, 0, nullptr);
    return 0;
}
class AbFlyDropTarget : public IDropTarget {
    LONG m_ref = 1;
    std::vector<std::wstring> m_files;
    std::vector<std::wstring> Extract(IDataObject* data) {
        std::vector<std::wstring> out;
        if (!data) return out;
        FORMATETC fe = { CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        STGMEDIUM med = {};
        if (SUCCEEDED(data->GetData(&fe, &med)) && med.hGlobal) {
            UINT n = DragQueryFileW((HDROP)med.hGlobal, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < n && i < 512; ++i) {
                UINT len = DragQueryFileW((HDROP)med.hGlobal, i, nullptr, 0);
                std::wstring p(len + 1, L'\0');
                if (DragQueryFileW((HDROP)med.hGlobal, i, &p[0], len + 1)) { p.resize(len); out.push_back(p); }
            }
            ReleaseStgMedium(&med);
        }
        return out;
    }
    int ZoneAt(POINTL ptl) {
        POINT pt = { ptl.x, ptl.y };
        if (g_abFlyWnd) ScreenToClient(g_abFlyWnd, &pt);
        return AbFlyHitTest(pt);
    }
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** pp) override {
        if (riid == IID_IUnknown || riid == IID_IDropTarget) { *pp = static_cast<IDropTarget*>(this); AddRef(); return S_OK; }
        *pp = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&m_ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return (ULONG)r;
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD, POINTL pt, DWORD* effect) override {
        m_files = Extract(data);
        g_abFlyHover = m_files.empty() ? -2 : ZoneAt(pt);
        if (g_abFlyWnd) InvalidateRect(g_abFlyWnd, nullptr, FALSE);
        *effect = m_files.empty() ? DROPEFFECT_NONE : DROPEFFECT_COPY;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL pt, DWORD* effect) override {
        int z = m_files.empty() ? -2 : ZoneAt(pt);
        if (z != g_abFlyHover) { g_abFlyHover = z; if (g_abFlyWnd) InvalidateRect(g_abFlyWnd, nullptr, FALSE); }
        *effect = (z == -2) ? DROPEFFECT_NONE : DROPEFFECT_COPY;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        g_abFlyHover = -2; m_files.clear();
        if (g_abFlyWnd) InvalidateRect(g_abFlyWnd, nullptr, FALSE);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD, POINTL pt, DWORD* effect) override {
        if (m_files.empty()) m_files = Extract(data);
        int z = ZoneAt(pt);
        *effect = DROPEFFECT_NONE;
        if (!m_files.empty() && z >= 0 && z < (int)g_abFlyPeers.size()) {
            DropSendFilesToPeer(g_abFlyPeers[(size_t)z], m_files);
            *effect = DROPEFFECT_COPY;
        } else if (!m_files.empty() && z == -1) {
            AbVaultCopyJob* job = new AbVaultCopyJob{ m_files };
            HANDLE th = CreateThread(nullptr, 0, AbVaultCopyThread, job, 0, nullptr);
            if (th) CloseHandle(th); else delete job;
            *effect = DROPEFFECT_COPY;
        }
        m_files.clear(); g_abFlyHover = -2;
        if (g_abFlyWnd) ShowWindow(g_abFlyWnd, SW_HIDE);
        return S_OK;
    }
};
static LRESULT CALLBACK AbFlyProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_TIMER:
        if (w == 1) {
            if (!IsWindowVisible(h)) { KillTimer(h, 1); return 0; }
            if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) { KillTimer(h, 1); ShowWindow(h, SW_HIDE); return 0; }
            if (GetTickCount64() - g_abFlyShownAt > 15000 && g_abFlyHover == -2) { KillTimer(h, 1); ShowWindow(h, SW_HIDE); return 0; }
            static size_t s_lastFlyPeers = (size_t)-1; static int s_lastFlyHover = -99; static bool s_lastFlyRun = false;
            bool run = AirBridgeRunning();
            if (g_abFlyPeers.size() != s_lastFlyPeers || g_abFlyHover != s_lastFlyHover || run != s_lastFlyRun) {
                s_lastFlyPeers = g_abFlyPeers.size(); s_lastFlyHover = g_abFlyHover; s_lastFlyRun = run;
                InvalidateRect(h, nullptr, FALSE);
            }
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        {
            Graphics g(mem); g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
            Ab477Theme th = Ab477GetTheme();
            FillRectC(g, th.bg, 0, 0, rc.right, rc.bottom);
            FillRectC(g, th.accent, 0, 0, rc.right, 3);
            AbEnsureInit();
            std::wstring title = L"AirBridge · " + g_abSet.room +
                (AirBridgeRunning() ? L" · " + AbRoomUrl() : L" · server off (:airbridge on)");
            DrawTextC(g, title, th.text, RectF(16.f, 10.f, (REAL)rc.right - 32.f, 20.f), 10.f, true);
            std::wstring sub = std::wstring(L"Clipboard sync ") + (g_abSet.clipSync ? L"ON" : L"OFF") +
                L" · drop on a peer to send, or on the vault to share with the room · Esc closes";
            DrawTextC(g, sub, th.muted, RectF(16.f, 30.f, (REAL)rc.right - 32.f, 16.f), 8.5f);
            if (g_abFlyPeers.empty()) {
                DrawTextC(g, L"No LocalSend peers found yet — vault drop still works",
                          th.muted, RectF(16.f, 62.f, (REAL)rc.right - 32.f, 20.f), 9.f);
            }
            for (int i = 0; i < (int)g_abFlyPeers.size() && i < 4; ++i) {
                RECT r = AbFlyZoneRect(i);
                bool hot = (g_abFlyHover == i);
                FillRectC(g, hot ? th.accent : th.card, r.left, r.top, r.right - r.left, r.bottom - r.top);
                DrawTextC(g, g_abFlyPeers[(size_t)i].alias, hot ? th.onAccent : th.text,
                          RectF((REAL)r.left + 6, (REAL)r.top + 6, (REAL)(r.right - r.left - 12), 20.f), 9.5f, true, StringAlignmentCenter);
                DrawTextC(g, g_abFlyPeers[(size_t)i].protocol + L" · drop to send",
                          hot ? th.onAccent : th.muted,
                          RectF((REAL)r.left + 6, (REAL)r.top + 26, (REAL)(r.right - r.left - 12), 16.f), 8.f, false, StringAlignmentCenter);
            }
            RECT v = AbFlyZoneRect(-1);
            bool vhot = (g_abFlyHover == -1);
            FillRectC(g, vhot ? RGB(35, 134, 54) : th.card, v.left, v.top, v.right - v.left, v.bottom - v.top);
            Pen dash(Color(160, GetRValue(th.accent), GetGValue(th.accent), GetBValue(th.accent)), 1.4f);
            dash.SetDashStyle(DashStyleDash);
            g.DrawRectangle(&dash, (int)v.left, (int)v.top, (int)(v.right - v.left - 1), (int)(v.bottom - v.top - 1));
            DrawTextC(g, L"Drop to share with room (vault)", vhot ? RGB(255, 255, 255) : th.text,
                      RectF((REAL)v.left, (REAL)v.top + 8, (REAL)(v.right - v.left), 22.f), 10.5f, true, StringAlignmentCenter);
            Ab477FlyoutPaintExtra(g, rc);
        }
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps); return 0; }
    case WM_NCDESTROY: KillTimer(h, 1); g_abFlyWnd = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static void AirBridgeFlyoutShow() {
    if (Ab478ServiceMode()) return;   // no interactive desktop in session 0
    AbEnsureInit();
    LocalSendStart();
    g_abFlyPeers = DropPeersSnapshot();
    g_abFlyHover = -2;
    if (!g_abFlyWnd || !IsWindow(g_abFlyWnd)) {
        WNDCLASSEXW wc = { sizeof(wc), 0, AbFlyProc, 0, 0, g_inst, nullptr, LoadCursorW(nullptr, IDC_ARROW),
                           nullptr, nullptr, L"StarDesktopAirFlyout", nullptr };
        RegisterClassExW(&wc);
        g_abFlyWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
                                     L"StarDesktopAirFlyout", L"AirBridge",
                                     WS_POPUP, 0, 0, AB_FLY_W, AB_FLY_H, nullptr, nullptr, g_inst, nullptr);
        if (!g_abFlyWnd) return;
        SetLayeredWindowAttributes(g_abFlyWnd, 0, 242, LWA_ALPHA);
        DWORD pref = 2; DwmSetWindowAttribute(g_abFlyWnd, 33, &pref, sizeof(pref));
        AbFlyDropTarget* dt = new AbFlyDropTarget();
        RegisterDragDrop(g_abFlyWnd, dt);
        dt->Release();
        SetTimer(g_abFlyWnd, 1, 250, nullptr);
    }
    POINT cur; GetCursorPos(&cur);
    HMONITOR mon = MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) }; GetMonitorInfoW(mon, &mi);
    int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - AB_FLY_W) / 2;
    int y = mi.rcWork.top + 10;
    g_abFlyShownAt = GetTickCount64();
    SetTimer(g_abFlyWnd, 1, 250, nullptr);
    SetWindowPos(g_abFlyWnd, HWND_TOPMOST, x, y, AB_FLY_W, AB_FLY_H, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_abFlyWnd, nullptr, FALSE);
    InvalidateRect(g_abFlyWnd, nullptr, FALSE);
}
// Hot-edge drag detection: while the server is on, holding the left button
// (dragging) against the top screen edge for ~600ms summons the flyout.
// True global drag-start detection is not available safely; see docs.
static DWORD WINAPI AbHotEdgeThread(LPVOID) {
    ULONGLONG edgeSince = 0;
    while (AirBridgeRunning()) {
        Sleep(100);
        bool dragging = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        POINT cur; GetCursorPos(&cur);
        HMONITOR mon = MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = { sizeof(mi) }; GetMonitorInfoW(mon, &mi);
        bool atEdge = dragging && cur.y <= mi.rcMonitor.top + 2 &&
                      cur.x > mi.rcMonitor.left + 200 && cur.x < mi.rcMonitor.right - 200;
        if (atEdge) {
            if (!edgeSince) edgeSince = GetTickCount64();
            else if (GetTickCount64() - edgeSince > 600 &&
                     (!g_abFlyWnd || !IsWindowVisible(g_abFlyWnd))) {
                edgeSince = 0;
                // window work must happen on the UI thread: post to taskbar
                if (g_taskbar) PostMessageW(g_taskbar, WM_APP_AIRFLYOUT, 0, 0);
            }
        } else edgeSince = 0;
    }
    InterlockedExchange(&g_abHotEdgeRunning, 0);
    return 0;
}

// ---- :airbridge command ----------------------------------------------------
static void AirBridgeCommand(const std::wstring& argRaw) {
    AbEnsureInit();
    std::wstring arg = Trim(argRaw);
    std::wstring low = Lower(arg);
    auto tip = [](const std::wstring& t) { AbTip(L"AirBridge", t, 0, false, nullptr, 0, nullptr); };
    auto status = [&]() {
        EnterCriticalSection(&g_abCs);
        std::wstring devs;
        ULONGLONG now = GetTickCount64();
        for (auto& kv : g_abDevices) {
            if (kv.second.kicked) continue;
            devs += L"\n• " + StFromUtf8(kv.second.name) + L" (" + StFromUtf8(kv.second.ip) + L")" +
                    (!kv.second.approved ? L" — waiting approval" :
                     (now - kv.second.lastSeen < 30000 ? L" — online" : L" — idle"));
        }
        std::wstring s = std::wstring(AirBridgeRunning() ? L"ON" : L"OFF") + L" · room \"" + g_abSet.room + L"\" · " +
            AbRoomUrl() + L"\nPIN " + (g_abSet.pin.empty() ? L"off" : L"on") +
            L" · capacity " + (g_abSet.capacity ? std::to_wstring(g_abSet.capacity) : std::wstring(L"unlimited")) +
            L" · uploads " + (g_abSet.uploads ? L"on" : L"off") +
            L" · clipboard " + (g_abSet.clipSync ? L"on" : L"off") +
            L" · chat " + (g_abSet.chat ? L"on" : L"off") +
            L" · whitelist " + (g_abSet.whitelist ? L"on" : L"off") + devs;
        LeaveCriticalSection(&g_abCs);
        s += Ab477StatusExtra();
        s += Ab478StatusExtra();
        s += Ab481StatusExtra();   // 4.81 ext pairings
        tip(s);
    };
    if (low.empty() || low == L"status") { status(); return; }
    if (low == L"on") {
        AirBridgeStart();
        ShowQrCard(L"AirBridge: " + g_abSet.room, L"Scan to join the room on Wi-Fi", AbRoomUrl());
        tip(L"Room is live at " + AbRoomUrl() + (g_abSet.pin.empty() ? L" (no PIN set — :airbridge pin 1234 to protect it)" : L" (PIN required)"));
        return;
    }
    if (low == L"off") { AirBridgeStop(); tip(L"Server off. Vault files stay in Downloads\\StarDrop\\Vault."); return; }
    if (low == L"qr") { if (!AirBridgeRunning()) AirBridgeStart(); ShowQrCard(L"AirBridge: " + g_abSet.room, L"Scan to join the room on Wi-Fi", AbRoomUrl()); return; }
    if (low == L"flyout" || low == L"drop") { AirBridgeFlyoutShow(); return; }
    if (low == L"vault") { ShellExecuteW(nullptr, L"open", AbVaultDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL); return; }
    auto starts = [&](const wchar_t* p) { return low.compare(0, wcslen(p), p) == 0; };
    auto rest = [&](size_t n) { return Trim(arg.substr(n)); };
    if (low == L"pin" || starts(L"pin ")) {   // not "pinqr" (toggle below)
        std::wstring v = rest(3);
        if (Lower(v) == L"off" || v.empty()) {
            EnterCriticalSection(&g_abCs); g_abSet.pin.clear(); LeaveCriticalSection(&g_abCs);
            AbSaveSettings(); tip(L"PIN off — anyone on your Wi-Fi can join.");
        }
        else if (v.size() == 4 && iswdigit(v[0]) && iswdigit(v[1]) && iswdigit(v[2]) && iswdigit(v[3])) {
            EnterCriticalSection(&g_abCs); g_abSet.pin = v; LeaveCriticalSection(&g_abCs);
            AbSaveSettings(); tip(L"Room PIN set. Devices must enter it to join.");
        } else tip(L"PIN must be exactly 4 digits, or: :airbridge pin off");
        return;
    }
    if (starts(L"room")) {
        std::wstring v = rest(4);
        if (!v.empty()) {
            EnterCriticalSection(&g_abCs); g_abSet.room = v.substr(0, 48); LeaveCriticalSection(&g_abCs);
            AbSaveSettings(); Ab477Broadcast("{\"type\":\"state\"}");
        }
        EnterCriticalSection(&g_abCs); std::wstring rn = g_abSet.room; LeaveCriticalSection(&g_abCs);
        tip(L"Room name: " + rn); return;
    }
    if (starts(L"capacity") || starts(L"limit")) {
        std::wstring v = rest(starts(L"capacity") ? 8 : 5);
        int n = _wtoi(v.c_str()); if (n < 0) n = 0; if (n > 100) n = 100;
        g_abSet.capacity = n; AbSaveSettings();
        tip(n ? L"Room capacity: " + std::to_wstring(n) + L" devices." : L"Room capacity: unlimited."); return;
    }
    struct Tog { const wchar_t* name; bool* field; const wchar_t* label; };
    Tog togs[] = { { L"uploads", &g_abSet.uploads, L"Uploads" }, { L"clip", &g_abSet.clipSync, L"Clipboard sync" },
                   { L"clipboard", &g_abSet.clipSync, L"Clipboard sync" }, { L"chat", &g_abSet.chat, L"Peer chat" },
                   { L"whitelist", &g_abSet.whitelist, L"Host approval whitelist" },
                   { L"pinqr", &g_abSet.pinInQr, L"PIN inside QR code" } };
    for (auto& t : togs) {
        if (starts(t.name)) {
            std::wstring v = Lower(rest(wcslen(t.name)));
            if (v == L"on" || v == L"1") *t.field = true;
            else if (v == L"off" || v == L"0") *t.field = false;
            else *t.field = !*t.field;
            AbSaveSettings();
            Ab477Broadcast("{\"type\":\"state\"}");
            tip(std::wstring(t.label) + (*t.field ? L" ON." : L" OFF.")); return;
        }
    }
    if (starts(L"approve") || starts(L"kick")) {
        bool approve = starts(L"approve");
        std::wstring who = Lower(rest(approve ? 7 : 4));
        int hit = 0;
        std::vector<std::string> kickedIds, approvedIds;   // 4.81
        EnterCriticalSection(&g_abCs);
        for (auto& kv : g_abDevices) {
            if (Lower(StFromUtf8(kv.second.name)) == who || Lower(StFromUtf8(kv.second.id)) == who) {
                if (approve) { kv.second.approved = true; kv.second.kicked = false; approvedIds.push_back(kv.second.id); }
                else { kv.second.kicked = true; kickedIds.push_back(kv.second.id); }
                hit++;
            }
        }
        LeaveCriticalSection(&g_abCs);
        for (auto& id : approvedIds) Ab481OnDeviceApproved(id);   // 4.81
        for (auto& id : kickedIds) { Ab481OnDeviceKicked(id); Ab477CloseDevice(id); }
        if (hit) { Ab477PresenceChanged(); Ab477Broadcast("{\"type\":\"state\"}"); }
        tip(hit ? (approve ? L"Approved." : L"Kicked — their session no longer works.")
                : L"No device named that. :airbridge status lists devices.");
        return;
    }
    if (Ab481Command(low, arg)) return;   // 4.81 exttokens, service refresh (before 4.78 service prefix)
    if (Ab477Command(low, arg)) return;
    tip(L"Usage: :airbridge on|off|status|qr|flyout|vault|hub · pin 1234|pin off · room <name> · "
        L"capacity <n> · uploads|clip|chat|whitelist on/off · approve <name> · kick <name> · "
        L"find <name> · accent #rrggbb · theme dark|light · confetti on/off · "
        L"dragflyout on/off · autostart on/off/windows · https on/off/qr · "
        L"mdns on/off · dragapps allow|deny|list · push status|test <name> · cert · pwa · "
        L"service install [auto]|uninstall|start|stop|status|refresh · "
        L"exttokens list|revoke <name|id|all>|expiry <days|never>");
}
