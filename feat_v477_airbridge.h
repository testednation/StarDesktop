// ============================================================================
// 4.77.0 AirBridge realtime + hub customization, native clean-room code.
// Included AFTER feat_v476_airbridge.h (uses its Ab* helpers/state); the 4.76
// header forward-declares the Ab477* hooks implemented here.
//   * WebSocket (RFC 6455) push at /ws with polling fallback in the web UI
//   * Drag-start flyout heuristic (WH_MOUSE_LL, only while server is on)
//   * Dynamic Island hub customization (accent / theme / confetti / Ctrl+K)
//   * Opt-in autostart (default OFF) + optional Windows Run entry
//   * Optional HTTPS (Schannel SSPI, self-signed cert, port 8976, default OFF)
// See docs/airbridge.md. Honest labels: drag detection and find-my-phone are
// Partial (heuristic / browser-tab limits); HTTPS is Partial (self-signed,
// unverified on real hardware until smoke-tested).
// 4.78.0 (feat_v478_airbridge.h, included at the end of this file): PWA +
// Web Push, drag-evidence v2, SAN cert + /cert download, mDNS, service host
// mode, Chrome extension token API.
// ============================================================================
#pragma comment(lib, "secur32.lib")   // Schannel SSPI (MSVC; MinGW: -lsecur32)
#pragma comment(lib, "crypt32.lib")   // cert store / self-signed cert (MinGW: -lcrypt32)
#define SECURITY_WIN32
// ntsecapi.h (via security.h) has an enumerator named Network, which clashes
// with devicetopology.h's Network already included by main.cpp. Rename it
// just for this include; nothing here uses that enumerator.
#define Network Ab477NtsecapiNetworkUnused
#include <security.h>
#undef Network
#include <schannel.h>
#include <wincrypt.h>
#include <memory>

// ---- 4.77 settings (registry, same store/pattern as 4.76) -------------------
struct Ab477Settings {
    DWORD accent = 0xFFFFFFFF;      // 0xFFFFFFFF = follow StarDesktop accent
    int theme = 0;                  // 0 dark, 1 light
    bool confetti = true;
    bool dragFlyout = true;         // only active while the server runs
    bool autostart = false;         // server starts with StarDesktop
    bool autostartWin = false;      // Windows Run entry present (ours)
    bool https = false;             // Schannel TLS listener on :8976
};
static Ab477Settings g_ab477Set;
static volatile LONG g_ab477Loaded = 0;
static void Ab477EnsureSettings() {
    if (InterlockedCompareExchange(&g_ab477Loaded, 1, 0) != 0) return;
    g_ab477Set.accent = RegGetDword(L"AbAccent", 0xFFFFFFFF);
    g_ab477Set.theme = RegGetDword(L"AbTheme", 0) ? 1 : 0;
    g_ab477Set.confetti = RegGetDword(L"AbConfetti", 1) != 0;
    g_ab477Set.dragFlyout = RegGetDword(L"AbDragFlyout", 1) != 0;
    g_ab477Set.autostart = RegGetDword(L"AbAutostart", 0) != 0;
    g_ab477Set.autostartWin = RegGetDword(L"AbAutostartWin", 0) != 0;
    g_ab477Set.https = RegGetDword(L"AbHttps", 0) != 0;
}
static void Ab477SaveSettings() {
    RegSetDword(L"AbAccent", g_ab477Set.accent);
    RegSetDword(L"AbTheme", (DWORD)g_ab477Set.theme);
    RegSetDword(L"AbConfetti", g_ab477Set.confetti ? 1 : 0);
    RegSetDword(L"AbDragFlyout", g_ab477Set.dragFlyout ? 1 : 0);
    RegSetDword(L"AbAutostart", g_ab477Set.autostart ? 1 : 0);
    RegSetDword(L"AbAutostartWin", g_ab477Set.autostartWin ? 1 : 0);
    RegSetDword(L"AbHttps", g_ab477Set.https ? 1 : 0);
}
// Pure helpers (self-tested): "#rrggbb" <-> COLORREF, theme names, hub input.
static bool Ab477ParseHexColor(const std::string& s, COLORREF& out) {
    size_t i = (!s.empty() && s[0] == '#') ? 1 : 0;
    if (s.size() - i != 6) return false;
    unsigned v = 0;
    for (size_t k = i; k < s.size(); ++k) {
        char c = s[k]; unsigned d;
        if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
        else return false;
        v = v * 16 + d;
    }
    out = RGB((v >> 16) & 255, (v >> 8) & 255, v & 255);
    return true;
}
static std::string Ab477HexColor(COLORREF c) {
    char b[16];
    sprintf_s(b, "#%02x%02x%02x", GetRValue(c), GetGValue(c), GetBValue(c));
    return b;
}
static int Ab477ParseTheme(const std::string& s) {   // 0 dark, 1 light, -1 invalid/keep
    std::string l = s;
    for (auto& c : l) c = (char)tolower((unsigned char)c);
    if (l == "dark") return 0;
    if (l == "light") return 1;
    return -1;
}
static bool Ab477ValidateHub(const std::string& accentHex, const std::string& theme, int confetti) {
    COLORREF c;
    if (!accentHex.empty() && accentHex != "reset" && !Ab477ParseHexColor(accentHex, c)) return false;
    if (!theme.empty() && Ab477ParseTheme(theme) < 0) return false;
    if (confetti < -1 || confetti > 1) return false;
    return true;
}
static Ab477Theme Ab477GetTheme() {
    Ab477EnsureSettings();
    Ab477Theme th;
    th.light = g_ab477Set.theme == 1;
    th.confetti = g_ab477Set.confetti;
    th.accent = g_ab477Set.accent == 0xFFFFFFFF ? C_ACCENT : (COLORREF)(g_ab477Set.accent & 0xFFFFFF);
    if (th.light) {
        th.bg = RGB(246, 248, 250); th.card = RGB(255, 255, 255);
        th.text = RGB(31, 35, 40);  th.muted = RGB(89, 99, 110);
    } else {
        th.bg = RGB(13, 17, 23);    th.card = RGB(30, 40, 56);
        th.text = RGB(240, 246, 252); th.muted = RGB(150, 165, 185);
    }
    int lum = (299 * GetRValue(th.accent) + 587 * GetGValue(th.accent) + 114 * GetBValue(th.accent)) / 1000;
    th.onAccent = lum > 150 ? RGB(12, 16, 22) : RGB(255, 255, 255);
    return th;
}
static bool Ab477SetHub(const std::string& accentHex, const std::string& theme, int confetti) {
    if (!Ab477ValidateHub(accentHex, theme, confetti)) return false;
    Ab477EnsureSettings();
    if (accentHex == "reset") g_ab477Set.accent = 0xFFFFFFFF;
    else if (!accentHex.empty()) { COLORREF c; Ab477ParseHexColor(accentHex, c); g_ab477Set.accent = (DWORD)c; }
    int t = Ab477ParseTheme(theme);
    if (t >= 0) g_ab477Set.theme = t;
    if (confetti >= 0) g_ab477Set.confetti = confetti != 0;
    Ab477SaveSettings();
    if (g_abFlyWnd && IsWindowVisible(g_abFlyWnd)) InvalidateRect(g_abFlyWnd, nullptr, FALSE);
    return true;
}

// ---- SHA-1 (RFC 3174) + base64 (RFC 4648), for the WS handshake ------------
static std::string Ab477Sha1Raw(const std::string& in) {
    uint32_t h[5] = { 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u };
    std::string msg = in;
    uint64_t bits = (uint64_t)in.size() * 8;
    msg.push_back((char)0x80);
    while (msg.size() % 64 != 56) msg.push_back('\0');
    for (int i = 7; i >= 0; --i) msg.push_back((char)(bits >> (i * 8)));
    auto rol = [](uint32_t v, int n) { return (v << n) | (v >> (32 - n)); };
    for (size_t off = 0; off < msg.size(); off += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = ((uint32_t)(unsigned char)msg[off + i * 4] << 24) |
                   ((uint32_t)(unsigned char)msg[off + i * 4 + 1] << 16) |
                   ((uint32_t)(unsigned char)msg[off + i * 4 + 2] << 8) |
                   (uint32_t)(unsigned char)msg[off + i * 4 + 3];
        for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20)      { f = (b & c) | (~b & d);          k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d;                   k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else             { f = b ^ c ^ d;                   k = 0xCA62C1D6u; }
            uint32_t tmp = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = tmp;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::string out;
    for (int i = 0; i < 5; ++i)
        for (int s = 24; s >= 0; s -= 8) out.push_back((char)(h[i] >> s));
    return out;
}
static std::string Ab477Base64(const std::string& in) {
    static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < in.size(); i += 3) {
        unsigned a = (unsigned char)in[i];
        unsigned b = i + 1 < in.size() ? (unsigned char)in[i + 1] : 0;
        unsigned c = i + 2 < in.size() ? (unsigned char)in[i + 2] : 0;
        out += T[a >> 2];
        out += T[((a & 3) << 4) | (b >> 4)];
        out += i + 1 < in.size() ? T[((b & 15) << 2) | (c >> 6)] : '=';
        out += i + 2 < in.size() ? T[c & 63] : '=';
    }
    return out;
}
static std::string Ab477WsAcceptKey(const std::string& clientKey) {
    return Ab477Base64(Ab477Sha1Raw(clientKey + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"));
}

// ---- RFC 6455 frame codec (pure, self-tested) -------------------------------
// maskKey != 0 -> client-style masked frame (used by tests; server sends raw).
static std::string Ab477WsEncodeFrame(int opcode, const std::string& payload,
                                      uint32_t maskKey = 0, bool fin = true) {
    std::string f;
    f.push_back((char)((fin ? 0x80 : 0) | (opcode & 0x0F)));
    unsigned char maskBit = maskKey ? 0x80 : 0;
    size_t n = payload.size();
    if (n < 126) {
        f.push_back((char)(maskBit | (unsigned char)n));
    } else if (n <= 0xFFFF) {
        f.push_back((char)(maskBit | 126));
        f.push_back((char)(n >> 8)); f.push_back((char)n);
    } else {
        f.push_back((char)(maskBit | 127));
        for (int i = 7; i >= 0; --i) f.push_back((char)((uint64_t)n >> (i * 8)));
    }
    if (maskKey) {
        unsigned char mk[4] = { (unsigned char)(maskKey >> 24), (unsigned char)(maskKey >> 16),
                                (unsigned char)(maskKey >> 8), (unsigned char)maskKey };
        f.append((const char*)mk, 4);
        for (size_t i = 0; i < n; ++i) f.push_back((char)(payload[i] ^ mk[i & 3]));
    } else f += payload;
    return f;
}
struct Ab477WsEvent { int opcode = 0; std::string payload; };  // 1/2 message, 8 close, 9 ping, 10 pong
struct Ab477WsParser {
    std::string buf;                 // unparsed bytes
    std::string frag;                // fragmented message being reassembled
    int fragOpcode = -1;
    bool error = false;
    bool requireMask = true;         // RFC 6455: clients MUST mask
    size_t maxMessage = 1u << 20;
    // Feed bytes; complete events appended to out. Returns false on protocol error.
    bool Feed(const char* p, size_t n, std::vector<Ab477WsEvent>& out) {
        if (error) return false;
        buf.append(p, n);
        while (true) {
            if (buf.size() < 2) return true;
            unsigned char b0 = (unsigned char)buf[0], b1 = (unsigned char)buf[1];
            bool fin = (b0 & 0x80) != 0;
            int opcode = b0 & 0x0F;
            bool masked = (b1 & 0x80) != 0;
            uint64_t len = b1 & 0x7F;
            size_t pos = 2;
            if (b0 & 0x70) { error = true; return false; }              // RSV must be 0
            if (requireMask && !masked) { error = true; return false; }
            if (len == 126) {
                if (buf.size() < pos + 2) return true;
                len = ((unsigned char)buf[pos] << 8) | (unsigned char)buf[pos + 1]; pos += 2;
            } else if (len == 127) {
                if (buf.size() < pos + 8) return true;
                len = 0;
                for (int i = 0; i < 8; ++i) len = (len << 8) | (unsigned char)buf[pos + i];
                pos += 8;
                if (len & (1ULL << 63)) { error = true; return false; }
            }
            bool control = opcode >= 8;
            if (control && (!fin || len > 125)) { error = true; return false; }
            if (!control && len > maxMessage) { error = true; return false; }
            unsigned char mk[4] = {};
            if (masked) {
                if (buf.size() < pos + 4) return true;
                memcpy(mk, buf.data() + pos, 4); pos += 4;
            }
            if (buf.size() < pos + len) return true;                    // wait for more
            std::string payload = buf.substr(pos, (size_t)len);
            if (masked) for (size_t i = 0; i < payload.size(); ++i) payload[i] ^= mk[i & 3];
            buf.erase(0, pos + (size_t)len);
            if (control) { out.push_back({ opcode, payload }); continue; }
            if (opcode == 0) {                                          // continuation
                if (fragOpcode < 0) { error = true; return false; }
                frag += payload;
                if (frag.size() > maxMessage) { error = true; return false; }
                if (fin) { out.push_back({ fragOpcode, frag }); frag.clear(); fragOpcode = -1; }
            } else if (opcode == 1 || opcode == 2) {
                if (fragOpcode >= 0) { error = true; return false; }   // interleaved new message
                if (fin) out.push_back({ opcode, payload });
                else { fragOpcode = opcode; frag = payload; }
            } else { error = true; return false; }
        }
    }
};

// ---- drag-start heuristic (pure decision, self-tested) ----------------------
// Partial by nature: Windows has no public "OLE drag started" event, and UIA
// Drag-pattern events (UIA_Drag_DragStartEventId) are only raised by elements
// implementing the Drag pattern (mostly XAML/UWP) — Explorer file surfaces do
// not raise them, so UIA cannot detect the drags that matter here.
// 4.78 evidence v2 (gathered by Ab477DragGather in feat_v478_airbridge.h):
// registered drag-image window classes, layered/transparent drag-image-like
// windows at the cursor, cursor-shape transition mid-drag (OLE no-drop/copy
// feedback), source exe/class user allow+deny lists, and a file-surface vs
// generic-container split. Generic containers (Explorer frame, file dialog)
// alone no longer suffice: they need OLE cursor feedback plus distance, which
// cuts false positives from window/tab/text drags starting in those frames.
enum Ab477CursorKind { AB477_CUR_ARROW = 0, AB477_CUR_IBEAM = 1, AB477_CUR_NODROP = 2,
                       AB477_CUR_SIZE = 3, AB477_CUR_OTHER = 4, AB477_CUR_HAND = 5 };
struct Ab477DragInputs {
    bool buttonDown = false;
    int movedPx = 0;
    long long heldMs = 0;
    bool dragImage = false;          // known drag-image window class visible
    bool layeredDragImage = false;   // layered+transparent+toolwindow at cursor
    bool sourceAllowlisted = false;  // file surface OR generic container
    bool sourceFileSurface = false;  // control that starts CF_HDROP drags
    bool sourceUserAllowed = false;  // :airbridge dragapps allow match
    bool sourceDenied = false;       // never-list or dragapps deny match
    bool onCaption = false;          // drag began on title bar / window frame
    int cursorKind = AB477_CUR_ARROW;
    bool cursorTransition = false;   // cursor shape changed mid-drag (OLE feedback)
    bool flyoutVisible = false;
    bool alreadyShownThisDrag = false;
};
static bool Ab477DragDecision(const Ab477DragInputs& in) {
    if (!in.buttonDown || in.alreadyShownThisDrag || in.flyoutVisible) return false;
    if (in.movedPx < 24 || in.heldMs < 200) return false;
    if (in.onCaption || in.sourceDenied) return false;
    if (in.cursorKind == AB477_CUR_IBEAM || in.cursorKind == AB477_CUR_SIZE) return false;
    if (in.dragImage) return true;   // strongest evidence: shell/app drag image
    bool oleFeedback = in.cursorKind == AB477_CUR_NODROP || in.cursorTransition;
    if (in.sourceUserAllowed && (oleFeedback || (in.movedPx >= 64 && in.heldMs >= 450)))
        return true;
    if (in.layeredDragImage && (in.sourceFileSurface || oleFeedback)) return true;
    if (in.sourceFileSurface && oleFeedback) return true;
    if (in.sourceFileSurface && in.movedPx >= 96 && in.heldMs >= 700 &&
        in.cursorKind != AB477_CUR_HAND) return true;   // long file-surface drag
    // Generic container only (Explorer frame / dialog root): demand OLE
    // cursor feedback AND real distance — window moves and tab drags that
    // merely start inside these frames stay quiet.
    if (in.sourceAllowlisted && !in.sourceFileSurface && oleFeedback &&
        in.movedPx >= 64 && in.heldMs >= 350) return true;
    return false;
}

// ---- WebSocket clients: registry, broadcast, upgrade, recv loop -------------
// One thread per connection (the existing AbConnThread becomes the WS loop
// after upgrade). Broadcasts snapshot the registry, then send per-client
// under that client's send lock; a failed send marks the client dead and
// shuts its socket down so its own thread unregisters and closes it.
struct Ab477WsClient {
    SOCKET s = INVALID_SOCKET;
    std::string devId;               // "" -> host browser (localhost)
    bool isHost = false;
    void* tls = nullptr;             // Ab477TlsCtx* when upgraded over HTTPS
    CRITICAL_SECTION sendCs;
    volatile LONG dead = 0;
    Ab477WsClient() { InitializeCriticalSection(&sendCs); }
    ~Ab477WsClient() { DeleteCriticalSection(&sendCs); }
};
static CRITICAL_SECTION g_ab477WsCs; static volatile LONG g_ab477WsCsInit = 0;
static std::vector<std::shared_ptr<Ab477WsClient>> g_ab477WsClients;
static void Ab477WsEnsureCs() {
    EnsureCsOnce(&g_ab477WsCsInit, &g_ab477WsCs);
}
static int Ab477WsClientCount() {
    Ab477WsEnsureCs();
    EnterCriticalSection(&g_ab477WsCs);
    int n = (int)g_ab477WsClients.size();
    LeaveCriticalSection(&g_ab477WsCs);
    return n;
}
static bool Ab477WsSendFrame(const std::shared_ptr<Ab477WsClient>& c, int opcode, const std::string& payload) {
    if (!c || InterlockedCompareExchange(&c->dead, 0, 0)) return false;
    std::string frame = Ab477WsEncodeFrame(opcode, payload);
    EnterCriticalSection(&c->sendCs);
    if (InterlockedCompareExchange(&c->dead, 0, 0)) { LeaveCriticalSection(&c->sendCs); return false; }
    bool ok = c->tls ? Ab477TlsSend(c->tls, frame.data(), frame.size())
                     : AbSendAll(c->s, frame.data(), frame.size());
    if (!ok) { InterlockedExchange(&c->dead, 1); shutdown(c->s, SD_BOTH); }
    LeaveCriticalSection(&c->sendCs);
    return ok;
}
// Push a JSON text event to every WS client (or only one device when
// onlyDev is non-empty; "host" targets host browsers). No-op when nobody is
// connected, so 4.76 polling clients are unaffected.
static void Ab477Broadcast(const std::string& json, const std::string& onlyDev) {
    Ab477WsEnsureCs();
    std::vector<std::shared_ptr<Ab477WsClient>> snap;
    EnterCriticalSection(&g_ab477WsCs);
    snap = g_ab477WsClients;
    LeaveCriticalSection(&g_ab477WsCs);
    for (auto& c : snap) {
        if (!onlyDev.empty()) {
            std::string id = c->devId.empty() ? "host" : c->devId;
            if (id != onlyDev) continue;
        }
        Ab477WsSendFrame(c, 1, json);
    }
}
static void Ab477PresenceChanged() {
    AbEnsureInit();
    EnterCriticalSection(&g_abCs);
    int online = AbOnlineCountLocked();
    LeaveCriticalSection(&g_abCs);
    Ab477Broadcast("{\"type\":\"presence\",\"online\":" + std::to_string(online) + "}", "");
}
static void Ab477CloseDevice(const std::string& devId) {
    Ab477WsEnsureCs();
    EnterCriticalSection(&g_ab477WsCs);
    auto snap = g_ab477WsClients;
    LeaveCriticalSection(&g_ab477WsCs);
    for (auto& c : snap)
        if (c->devId == devId) { InterlockedExchange(&c->dead, 1); shutdown(c->s, SD_BOTH); }
}
static void Ab477CloseAllWs() {
    Ab477WsEnsureCs();
    EnterCriticalSection(&g_ab477WsCs);
    auto snap = g_ab477WsClients;
    LeaveCriticalSection(&g_ab477WsCs);
    for (auto& c : snap) { InterlockedExchange(&c->dead, 1); shutdown(c->s, SD_BOTH); }
}
// Inbound WS action: same room toggles + state as the HTTP endpoints, so a
// WS client cannot do anything a polling client could not.
static void Ab477WsHandleMessage(const std::shared_ptr<Ab477WsClient>& c, const std::string& msg) {
    std::string type = AbJsonGetStr(msg, "type");
    AbEnsureInit();
    if (type == "hello") {
        Ab477WsSendFrame(c, 1, "{\"type\":\"state\"}");
        return;
    }
    if (type == "chat" || type == "ping") {
        bool on; EnterCriticalSection(&g_abCs); on = g_abSet.chat; LeaveCriticalSection(&g_abCs);
        if (!on && !c->isHost) return;
        std::string text = AbJsonGetStr(msg, "text");
        std::string to = AbJsonGetStr(msg, "to");
        bool ping = type == "ping";
        EnterCriticalSection(&g_abCs);
        AbChatMsg m; m.seq = ++g_abChatSeq; m.from = c->devId; m.to = to; m.text = text; m.ping = ping;
        g_abChat.push_back(m);
        if (g_abChat.size() > 200) g_abChat.erase(g_abChat.begin(), g_abChat.begin() + (g_abChat.size() - 200));
        std::string fromName = "Host";
        auto it = g_abDevices.find(c->devId); if (it != g_abDevices.end()) fromName = it->second.name;
        long long seq = m.seq;
        LeaveCriticalSection(&g_abCs);
        if (ping && to == "host") {
            if (!Ab478ServiceMode()) { Beep(880, 220); Beep(1174, 260); }
            AbTip(L"AirBridge ping", StFromUtf8(fromName) + L" pinged this PC.", 0, false, nullptr, 0, nullptr);
        }
        std::string ev = std::string("{\"type\":\"") + (ping ? "ping" : "chat") + "\",\"seq\":" +
            std::to_string(seq) + ",\"from\":\"" + JsonEsc(fromName) + "\",\"to\":\"" + JsonEsc(to) +
            "\",\"ping\":" + (ping ? "true" : "false") + ",\"text\":\"" + JsonEsc(text) + "\"}";
        Ab477Broadcast(ev, to.empty() ? "" : to);
        if (!to.empty() && to != c->devId) Ab477Broadcast(ev, c->devId.empty() ? "host" : c->devId);
        if (ping && !to.empty() && to != "host")
            Ab478PushToDevice(to, "AirBridge ping", fromName + " pinged you", false);
        return;
    }
    if (type == "clip") {
        bool on; EnterCriticalSection(&g_abCs); on = g_abSet.clipSync; LeaveCriticalSection(&g_abCs);
        if (!on && !c->isHost) return;
        std::string text = AbJsonGetStr(msg, "text");
        if (text.size() > 262144) return;
        std::string hash = AbHex(AbSha256Raw(text));
        std::string from = "Host"; long long seq = 0; bool apply = false;
        EnterCriticalSection(&g_abCs);
        auto it = g_abDevices.find(c->devId); if (it != g_abDevices.end()) from = it->second.name;
        apply = AbClipPeerShouldApply(g_abClipState, hash);
        if (apply) {
            g_abClipState.lastAppliedHash = hash;
            g_abClipText = text; g_abClipFrom = from; seq = ++g_abClipSeq;
        }
        LeaveCriticalSection(&g_abCs);
        if (apply) {
            if (!c->isHost) AbSetHostClipboard(StFromUtf8(text));
            bool trunc = text.size() > 65536;
            Ab477Broadcast("{\"type\":\"clip\",\"seq\":" + std::to_string(seq) + ",\"from\":\"" +
                           JsonEsc(from) + "\",\"truncated\":" + (trunc ? "true" : "false") +
                           ",\"text\":\"" + JsonEsc(trunc ? text.substr(0, 65536) : text) + "\"}", "");
        }
        return;
    }
}
// HTTP Upgrade at /ws. Auth (session cookie / host) and LAN checks were done
// by AbConnThread before calling. Returns true when it took ownership of the
// socket (+ TLS context) and closed both; false after sending an HTTP error,
// leaving close to the caller.
static bool Ab477WsUpgrade(SOCKET s, const std::string& head, const std::string& devId,
                           bool isHost, const std::string& leftover) {
    std::string upgrade = AbHeaderVal(head, "upgrade");
    std::string connHdr = AbHeaderVal(head, "connection");
    std::string key = AbHeaderVal(head, "sec-websocket-key");
    std::string version = AbHeaderVal(head, "sec-websocket-version");
    auto low = [](std::string v) { for (auto& ch : v) ch = (char)tolower((unsigned char)ch); return v; };
    if (low(upgrade) != "websocket" || low(connHdr).find("upgrade") == std::string::npos ||
        key.empty() || (!version.empty() && version != "13")) {
        AbJson(s, 400, "{\"error\":\"websocket upgrade required\"}");
        return false;
    }
    DWORD sto = 5000; setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&sto, sizeof(sto));
    std::string resp = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                       "Connection: Upgrade\r\nSec-WebSocket-Accept: " + Ab477WsAcceptKey(key) + "\r\n\r\n";
    if (!AbSendAll(s, resp.data(), resp.size())) return false;
    auto client = std::make_shared<Ab477WsClient>();
    client->s = s; client->devId = devId; client->isHost = isHost; client->tls = g_abTlsCtx;
    Ab477WsEnsureCs();
    EnterCriticalSection(&g_ab477WsCs);
    g_ab477WsClients.push_back(client);
    LeaveCriticalSection(&g_ab477WsCs);
    Ab477PresenceChanged();
    Ab477WsParser parser;
    std::vector<Ab477WsEvent> events;
    bool open = true;
    ULONGLONG lastPing = GetTickCount64();
    auto handleEvents = [&]() {
        for (auto& ev : events) {
            if (ev.opcode == 9) Ab477WsSendFrame(client, 10, ev.payload);          // ping -> pong
            else if (ev.opcode == 8) { Ab477WsSendFrame(client, 8, ev.payload); open = false; }
            else if (ev.opcode == 1) Ab477WsHandleMessage(client, ev.payload);
            // binary + pong: ignored (push channel is text JSON)
        }
        events.clear();
    };
    if (!leftover.empty()) {
        if (!parser.Feed(leftover.data(), leftover.size(), events)) open = false;
        handleEvents();
    }
    char buf[16384];
    while (open && AirBridgeRunning() && !client->dead) {
        int r = AbRecv(s, buf, sizeof(buf));
        if (r == -2) {   // recv timeout: keepalive ping + re-check membership
            if (!devId.empty()) {
                EnterCriticalSection(&g_abCs);
                auto it = g_abDevices.find(devId);
                bool ok = it != g_abDevices.end() && !it->second.kicked && it->second.approved;
                if (ok) it->second.lastSeen = GetTickCount64();
                LeaveCriticalSection(&g_abCs);
                if (!ok) break;   // kicked / unapproved while connected
            }
            if (GetTickCount64() - lastPing >= 25000) {
                lastPing = GetTickCount64();
                if (!Ab477WsSendFrame(client, 9, "")) break;
            }
            continue;
        }
        if (r <= 0) break;
        if (!devId.empty()) {
            EnterCriticalSection(&g_abCs);
            auto it = g_abDevices.find(devId);
            if (it != g_abDevices.end()) it->second.lastSeen = GetTickCount64();
            LeaveCriticalSection(&g_abCs);
        }
        if (!parser.Feed(buf, (size_t)r, events)) {   // protocol error -> close 1002
            std::string code; code.push_back((char)(1002 >> 8)); code.push_back((char)(1002 & 255));
            Ab477WsSendFrame(client, 8, code);
            break;
        }
        handleEvents();
    }
    EnterCriticalSection(&g_ab477WsCs);
    g_ab477WsClients.erase(std::remove(g_ab477WsClients.begin(), g_ab477WsClients.end(), client),
                           g_ab477WsClients.end());
    LeaveCriticalSection(&g_ab477WsCs);
    EnterCriticalSection(&client->sendCs);
    InterlockedExchange(&client->dead, 1);
    if (client->tls) { Ab477TlsClose(client->tls); client->tls = nullptr; }
    closesocket(s);
    LeaveCriticalSection(&client->sendCs);
    Ab477PresenceChanged();
    return true;
}

// ---- hub state for /api/state + :airbridge status ---------------------------
static void Ab477EnsureDragThread();                 // drag hook thread (below)
static void Ab477HttpsSync();                        // start/stop TLS listener to match settings
static std::wstring Ab477HttpsStatusLine();          // "" when https off
static std::string Ab477StateJsonExtra(bool isHost, const std::string& devId) {
    Ab477EnsureSettings();
    Ab477Theme th = Ab477GetTheme();
    return ",\"host\":" + std::string(isHost ? "true" : "false") +
           ",\"me\":\"" + JsonEsc(devId.empty() ? "host" : devId) + "\"" +
           ",\"ws\":true,\"https\":" + std::string(g_ab477Set.https ? "true" : "false") +
           ",\"dragflyout\":" + std::string(g_ab477Set.dragFlyout ? "true" : "false") +
           ",\"hub\":{\"accent\":\"" + Ab477HexColor(th.accent) + "\",\"theme\":\"" +
           (th.light ? "light" : "dark") + "\",\"confetti\":" + (th.confetti ? "true" : "false") + "}" +
           Ab478StateJsonExtra() + Ab481StateJsonExtra(isHost);   // 4.81 extTokens (host-only)
}
static std::wstring Ab477StatusExtra() {
    Ab477EnsureSettings();
    std::wstring s = L"\nWebSocket push: " + std::to_wstring(Ab477WsClientCount()) + L" client(s) · drag-start flyout " +
        (g_ab477Set.dragFlyout ? L"on" : L"off") + L" · autostart " + (g_ab477Set.autostart ? L"on" : L"off") +
        (g_ab477Set.autostartWin ? L" (+Windows logon)" : L"") +
        L"\nHub: " + std::wstring(g_ab477Set.theme ? L"light" : L"dark") + L" theme · accent " +
        StFromUtf8(Ab477HexColor(Ab477GetTheme().accent)) + L" · confetti " + (g_ab477Set.confetti ? L"on" : L"off");
    std::wstring hs = Ab477HttpsStatusLine();
    if (!hs.empty()) s += L"\n" + hs;
    return s;
}
// Find-my-phone: instant WS push (vibrate/beep/flash in the tab); falls back
// to a polling ping record when that device has no live WS connection.
// Partial: needs the room tab open; iOS Safari has no navigator.vibrate.
static int Ab477FindPhone(const std::string& toDev) {
    AbEnsureInit();
    std::string name;
    EnterCriticalSection(&g_abCs);
    auto it = g_abDevices.find(toDev);
    if (it == g_abDevices.end() || it->second.kicked) { LeaveCriticalSection(&g_abCs); return -1; }
    name = it->second.name;
    LeaveCriticalSection(&g_abCs);
    Ab477WsEnsureCs();
    EnterCriticalSection(&g_ab477WsCs);
    auto snap = g_ab477WsClients;
    LeaveCriticalSection(&g_ab477WsCs);
    int sent = 0;
    for (auto& c : snap)
        if (c->devId == toDev && Ab477WsSendFrame(c, 1, "{\"type\":\"findphone\",\"from\":\"Host\"}")) sent++;
    if (sent == 0) {
        // Web Push next: rings the installed PWA even with the tab closed.
        // Polling ping below remains for devices without a subscription.
        Ab478PushToDevice(toDev, "Find my phone",
                          "The host is ringing this device", true);
        EnterCriticalSection(&g_abCs);
        AbChatMsg m; m.seq = ++g_abChatSeq; m.from = ""; m.to = toDev; m.ping = true;
        m.text = "find-my-phone";
        g_abChat.push_back(m);
        if (g_abChat.size() > 200) g_abChat.erase(g_abChat.begin(), g_abChat.begin() + (g_abChat.size() - 200));
        LeaveCriticalSection(&g_abCs);
    }
    (void)name;
    return sent;
}
// Transfer-complete hook: web confetti via progress-done push, flyout
// confetti dots (paint hook) + toast, both gated by the confetti toggle.
static volatile ULONGLONG g_ab477ConfettiStart = 0;
static void Ab477OnTransferComplete(const std::wstring& name, const std::string& fromDev, bool toast) {
    Ab477EnsureSettings();
    Ab477Broadcast("{\"type\":\"vault\"}", "");
    Ab477Broadcast("{\"type\":\"transfer\",\"name\":\"" + JsonEsc(StToUtf8(name)) +
                   "\",\"from\":\"" + JsonEsc(fromDev.empty() ? "host" : fromDev) + "\"}", "");
    if (!g_ab477Set.confetti) return;
    g_ab477ConfettiStart = GetTickCount64();
    if (g_abFlyWnd && IsWindowVisible(g_abFlyWnd)) InvalidateRect(g_abFlyWnd, nullptr, FALSE);
    if (toast)
        AbTip(L"AirBridge transfer complete", name + L" is in the room vault.", 0, false, nullptr, 0, nullptr);
}
static void Ab477FlyoutPaintExtra(Graphics& g, RECT rc) {
    ULONGLONG start = g_ab477ConfettiStart;
    if (!start) return;
    ULONGLONG el = GetTickCount64() - start;
    if (el > 1800) { g_ab477ConfettiStart = 0; return; }
    static const COLORREF cols[6] = { RGB(88,166,255), RGB(35,134,54), RGB(255,140,0),
                                      RGB(219,97,162), RGB(163,113,247), RGB(240,246,252) };
    for (int i = 0; i < 48; ++i) {
        unsigned seed = (unsigned)(i * 2654435761u);
        int x0 = (int)(seed % (unsigned)(rc.right > 1 ? rc.right : 1));
        int speed = 60 + (int)((seed >> 8) % 90);            // px per second
        int y = (int)((el * (ULONGLONG)speed) / 1000) - (int)((seed >> 16) % 40);
        if (y < 0 || y > rc.bottom) continue;
        int sway = (int)(8.0 * sin((double)el / 180.0 + i));
        FillRectC(g, cols[i % 6], x0 + sway, y, 5, 8, 220);
    }
}

// ---- autostart (opt-in, default OFF) ----------------------------------------
// Run entry uses its own value name so it never fights StarDesktop's own
// shell autostart toggle ("StarDesktop" value in main.cpp).
static bool Ab477RunEntrySet(bool enable) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                        0, nullptr, 0, KEY_SET_VALUE | KEY_QUERY_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return false;
    LONG r;
    if (enable) {
        wchar_t exe[MAX_PATH * 2] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
        std::wstring v = std::wstring(L"\"") + exe + L"\"";
        r = RegSetValueExW(k, L"StarDesktopAirBridge", 0, REG_SZ, (const BYTE*)v.c_str(),
                           (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    } else {
        r = RegDeleteValueW(k, L"StarDesktopAirBridge");
        if (r == ERROR_FILE_NOT_FOUND) r = ERROR_SUCCESS;
    }
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}
// Parent calls this once at startup (UI thread). No-op unless the user opted
// in with :airbridge autostart on. Never shows the QR card.
static void AirBridge477MaybeAutostart() {
    AbEnsureInit();
    Ab477EnsureSettings();
    if (!g_ab477Set.autostart || AirBridgeRunning()) return;
    AirBridgeStart();
    AbTip(L"AirBridge autostart", L"Room server is on at " + AbRoomUrl() +
            (g_abSet.pin.empty() ? L" (no PIN set)" : L" (PIN required)") +
            L". :airbridge off stops it.", 0, false, nullptr, 0, nullptr);
}

// ---- :airbridge 4.77 subcommands (called from AirBridgeCommand) -------------
static bool Ab477Command(const std::wstring& low, const std::wstring& arg) {
    Ab477EnsureSettings();
    auto tip = [](const std::wstring& t) { AbTip(L"AirBridge", t, 0, false, nullptr, 0, nullptr); };
    auto starts = [&](const wchar_t* p) { return low.compare(0, wcslen(p), p) == 0; };
    auto rest = [&](size_t n) { return Trim(arg.substr(n)); };
    auto restLow = [&](size_t n) { return Lower(rest(n)); };
    if (starts(L"dragflyout")) {
        std::wstring v = restLow(10);
        if (v == L"on" || v == L"1") g_ab477Set.dragFlyout = true;
        else if (v == L"off" || v == L"0") g_ab477Set.dragFlyout = false;
        else if (v.empty()) g_ab477Set.dragFlyout = !g_ab477Set.dragFlyout;
        else { tip(L"Usage: :airbridge dragflyout on|off"); return true; }
        Ab477SaveSettings();
        if (g_ab477Set.dragFlyout && AirBridgeRunning()) Ab477EnsureDragThread();
        tip(std::wstring(L"Drag-start flyout ") + (g_ab477Set.dragFlyout
            ? L"ON — dragging files from Explorer/desktop summons the flyout while the server is on (heuristic; hot-edge hold still works)."
            : L"OFF — hot-edge hold, :airbridge flyout and the radar button still work."));
        return true;
    }
    if (starts(L"autostart")) {
        std::wstring v = restLow(9);
        if (v == L"on" || v == L"1") {
            g_ab477Set.autostart = true; Ab477SaveSettings();
            tip(L"Autostart ON — the room server will start with StarDesktop. It stays off until then; :airbridge on starts it now.");
        } else if (v == L"off" || v == L"0") {
            g_ab477Set.autostart = false; g_ab477Set.autostartWin = false;
            Ab477RunEntrySet(false); Ab477SaveSettings();
            tip(L"Autostart OFF (Windows logon entry removed too). Server state unchanged.");
        } else if (v == L"windows" || v == L"windows on" || v == L"windows 1") {
            g_ab477Set.autostart = true; g_ab477Set.autostartWin = true;
            bool ok = Ab477RunEntrySet(true); Ab477SaveSettings();
            tip(ok ? L"Windows logon autostart ON — StarDesktop starts at logon and the room server starts with it."
                   : L"Could not write the Windows Run entry; server autostart with StarDesktop is still ON.");
        } else if (v == L"windows off" || v == L"windows 0") {
            g_ab477Set.autostartWin = false; Ab477RunEntrySet(false); Ab477SaveSettings();
            tip(L"Windows logon entry removed. Server still autostarts when StarDesktop runs (:airbridge autostart off stops that).");
        } else if (v.empty()) {
            tip(std::wstring(L"Autostart ") + (g_ab477Set.autostart ? L"ON" : L"OFF") +
                (g_ab477Set.autostartWin ? L" (+Windows logon)" : L"") +
                L". Usage: :airbridge autostart on|off|windows [on|off]");
        } else tip(L"Usage: :airbridge autostart on|off|windows [on|off]");
        return true;
    }
    if (starts(L"https")) {
        std::wstring v = restLow(5);
        if (v == L"on" || v == L"1") {
            g_ab477Set.https = true; Ab477SaveSettings(); Ab477HttpsSync();
            tip(L"HTTPS ON (self-signed, port 8976) — " +
                (AirBridgeRunning() ? Ab477HttpsStatusLine()
                                    : std::wstring(L"starts with the server (:airbridge on). Browsers will warn about the self-signed certificate; check the fingerprint in :airbridge status.")));
        } else if (v == L"off" || v == L"0") {
            g_ab477Set.https = false; Ab477SaveSettings(); Ab477HttpsSync();
            tip(L"HTTPS OFF. Plain HTTP on 8974 is unaffected.");
        } else if (v == L"qr") {
            if (!g_ab477Set.https) { tip(L"HTTPS is off — :airbridge https on first."); return true; }
            if (!AirBridgeRunning()) AirBridgeStart();
            Ab477HttpsSync();
            std::wstring url = L"https://" + DropGetLanIp() + L":8976/";
            ShowQrCard(L"AirBridge HTTPS: " + g_abSet.room,
                       L"Self-signed — browser will warn. " + Ab477HttpsStatusLine(), url);
        } else {
            tip(std::wstring(L"HTTPS ") + (g_ab477Set.https ? L"ON" : L"OFF") +
                L" (self-signed Schannel TLS, port 8976, alongside HTTP 8974). " +
                Ab477HttpsStatusLine() + L" Usage: :airbridge https on|off|qr");
        }
        return true;
    }
    if (starts(L"accent")) {
        std::wstring v = restLow(6);
        if (v.empty()) {
            tip(L"Hub accent: " + StFromUtf8(Ab477HexColor(Ab477GetTheme().accent)) +
                (g_ab477Set.accent == 0xFFFFFFFF ? L" (following StarDesktop accent)" : L"") +
                L". Usage: :airbridge accent #rrggbb|reset");
        } else if (Ab477SetHub(StToUtf8(v), "", -1)) {
            Ab477Broadcast("{\"type\":\"state\"}", "");
            tip(L"Hub accent set to " + StFromUtf8(Ab477HexColor(Ab477GetTheme().accent)) + L" (web UI + flyout).");
        } else tip(L"Accent must be #rrggbb or reset, e.g. :airbridge accent #58a6ff");
        return true;
    }
    if (starts(L"theme")) {
        std::wstring v = restLow(5);
        if (v.empty()) tip(std::wstring(L"Hub theme: ") + (g_ab477Set.theme ? L"light" : L"dark") +
                           L". Usage: :airbridge theme dark|light");
        else if (Ab477SetHub("", StToUtf8(v), -1)) {
            Ab477Broadcast("{\"type\":\"state\"}", "");
            tip(std::wstring(L"Hub theme: ") + (g_ab477Set.theme ? L"light" : L"dark") + L" (web UI + flyout).");
        } else tip(L"Usage: :airbridge theme dark|light");
        return true;
    }
    if (starts(L"confetti")) {
        std::wstring v = restLow(8);
        if (v == L"on" || v == L"1") g_ab477Set.confetti = true;
        else if (v == L"off" || v == L"0") g_ab477Set.confetti = false;
        else if (v.empty()) g_ab477Set.confetti = !g_ab477Set.confetti;
        else { tip(L"Usage: :airbridge confetti on|off"); return true; }
        Ab477SaveSettings();
        Ab477Broadcast("{\"type\":\"state\"}", "");
        tip(std::wstring(L"Confetti ") + (g_ab477Set.confetti ? L"ON — web UI burst + flyout toast on transfer complete." : L"OFF."));
        return true;
    }
    if (starts(L"find") || starts(L"ring")) {
        std::wstring who = Lower(rest(starts(L"find") ? 4 : 4));
        if (who.empty()) { tip(L"Usage: :airbridge find <device name> — vibrates/rings that device's room tab."); return true; }
        std::string id;
        EnterCriticalSection(&g_abCs);
        for (auto& kv : g_abDevices)
            if (!kv.second.kicked && Lower(StFromUtf8(kv.second.name)) == who) id = kv.second.id;
        LeaveCriticalSection(&g_abCs);
        if (id.empty()) { tip(L"No device named that. :airbridge status lists devices."); return true; }
        int sent = Ab477FindPhone(id);
        tip(sent > 0 ? L"Ringing " + who + L" now (WebSocket push)."
                     : L"No live connection for " + who + L" — sent Web Push (if subscribed) and queued a ping for its next poll. iOS needs the Home Screen app for push and cannot vibrate.");
        return true;
    }
    if (low == L"hub") {
        tip(L"Hub customization: :airbridge accent #rrggbb|reset · theme dark|light · confetti on|off · "
            L"room <name> · dragflyout on|off · dragapps allow|deny|list · autostart on|off|windows · "
            L"https on|off|qr · cert · pwa · mdns on|off · push status|test <name> · "
            L"service install [auto]|uninstall|start|stop|status · find <name>. "
            L"The web UI hub card and Ctrl+K palette do the same from a browser (host browser persists room-wide).");
        return true;
    }
    if (Ab478Command(low, arg)) return true;   // 4.78: mdns/dragapps/service/push/cert/pwa
    return false;
}

// ---- drag-start flyout: WH_MOUSE_LL on a dedicated pumping thread -----------
// The hook proc only records button state/positions into atomics and posts a
// thread message; all window/class/cursor inspection happens in the thread
// loop, so the hook itself stays far under the low-level hook timeout.
// Installed only while the server is running AND dragflyout is on.
static volatile LONG g_ab477DragThreadRunning = 0;
static volatile LONG g_ab477HookOk = 0;
static volatile LONG g_ab477BtnDown = 0;
static volatile LONG g_ab477DownX = 0, g_ab477DownY = 0, g_ab477CurX = 0, g_ab477CurY = 0;
static volatile ULONGLONG g_ab477DownTick = 0;
static DWORD g_ab477DragThreadId = 0;
static const UINT AB477_TM_EVAL = WM_USER + 41;   // thread messages
static const UINT AB477_TM_UP = WM_USER + 42;
static LRESULT CALLBACK Ab477MouseProc(int code, WPARAM w, LPARAM l) {
    if (code >= 0) {
        const MSLLHOOKSTRUCT* ms = (const MSLLHOOKSTRUCT*)l;
        if (w == WM_LBUTTONDOWN) {
            InterlockedExchange(&g_ab477DownX, ms->pt.x);
            InterlockedExchange(&g_ab477DownY, ms->pt.y);
            InterlockedExchange(&g_ab477CurX, ms->pt.x);
            InterlockedExchange(&g_ab477CurY, ms->pt.y);
            g_ab477DownTick = GetTickCount64();
            InterlockedExchange(&g_ab477BtnDown, 1);
        } else if (w == WM_MOUSEMOVE && g_ab477BtnDown) {
            InterlockedExchange(&g_ab477CurX, ms->pt.x);
            InterlockedExchange(&g_ab477CurY, ms->pt.y);
            long dx = ms->pt.x - g_ab477DownX, dy = ms->pt.y - g_ab477DownY;
            static volatile ULONGLONG lastPost = 0;
            ULONGLONG now = GetTickCount64();
            if (dx * dx + dy * dy >= 24 * 24 && g_ab477DragThreadId && now - lastPost >= 100) {
                lastPost = now;
                PostThreadMessageW(g_ab477DragThreadId, AB477_TM_EVAL, 0, 0);
            }
        } else if (w == WM_LBUTTONUP) {
            InterlockedExchange(&g_ab477BtnDown, 0);
            if (g_ab477DragThreadId) PostThreadMessageW(g_ab477DragThreadId, AB477_TM_UP, 0, 0);
        }
    }
    return CallNextHookEx(nullptr, code, w, l);
}
static bool Ab477ClassIs(const std::wstring& cls, const wchar_t* const* list, size_t n) {
    for (size_t i = 0; i < n; ++i) if (cls == list[i]) return true;
    return false;
}
static DWORD WINAPI Ab477DragThread(LPVOID) {
    g_ab477DragThreadId = GetCurrentThreadId();
    HHOOK hook = nullptr;
    bool shownThisDrag = false;
    HCURSOR firstCursor = nullptr;   // cursor at drag start (transition evidence)
    ULONGLONG lastEval = 0, cooldownUntil = 0;
    while (AirBridgeRunning()) {
        Ab477EnsureSettings();
        bool want = g_ab477Set.dragFlyout;
        if (want && !hook) {
            hook = SetWindowsHookExW(WH_MOUSE_LL, Ab477MouseProc, GetModuleHandleW(nullptr), 0);
            InterlockedExchange(&g_ab477HookOk, hook ? 1 : 0);
        } else if (!want && hook) {
            UnhookWindowsHookEx(hook); hook = nullptr;
            InterlockedExchange(&g_ab477HookOk, 0);
        }
        if (!g_ab477BtnDown && shownThisDrag && (!g_abFlyWnd || !IsWindowVisible(g_abFlyWnd)))
            shownThisDrag = false;
        MSG msg;
        bool hadMsg = false;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            hadMsg = true;
            if (msg.message == AB477_TM_UP) {
                firstCursor = nullptr;
                if (shownThisDrag && g_abFlyWnd && IsWindowVisible(g_abFlyWnd) && g_abFlyHover == -2)
                    ShowWindow(g_abFlyWnd, SW_HIDE);   // released away from any zone
                shownThisDrag = false;
                cooldownUntil = GetTickCount64() + 300;
            } else if (msg.message == AB477_TM_EVAL && hook && g_ab477BtnDown &&
                       !shownThisDrag && GetTickCount64() >= cooldownUntil &&
                       GetTickCount64() - lastEval >= 120) {
                lastEval = GetTickCount64();
                POINT down = { g_ab477DownX, g_ab477DownY };
                POINT cur = { g_ab477CurX, g_ab477CurY };
                long dx = cur.x - down.x, dy = cur.y - down.y;
                Ab477DragInputs in;
                in.buttonDown = g_ab477BtnDown != 0;
                in.movedPx = (int)sqrt((double)(dx * dx + dy * dy));
                in.heldMs = (long long)(GetTickCount64() - g_ab477DownTick);
                in.flyoutVisible = g_abFlyWnd && IsWindowVisible(g_abFlyWnd);
                in.alreadyShownThisDrag = shownThisDrag;
                Ab477DragGather(in, down, cur, firstCursor);   // 4.78 evidence v2
                if (Ab481DragEval(in, down, g_ab477DownTick)) {   // 4.81 evidence tracker; sourceDenied covers the never-list
                    shownThisDrag = true;
                    if (g_taskbar) PostMessageW(g_taskbar, WM_APP_AIRFLYOUT, 0, 0);
                }
            }
        }
        if (!hadMsg) Sleep(30);
    }
    if (hook) UnhookWindowsHookEx(hook);
    InterlockedExchange(&g_ab477HookOk, 0);
    g_ab477DragThreadId = 0;
    InterlockedExchange(&g_ab477DragThreadRunning, 0);
    return 0;
}
static void Ab477EnsureDragThread() {
    if (InterlockedCompareExchange(&g_ab477DragThreadRunning, 1, 0) != 0) return;
    HANDLE th = CreateThread(nullptr, 0, Ab477DragThread, nullptr, 0, nullptr);
    if (th) CloseHandle(th);
    else InterlockedExchange(&g_ab477DragThreadRunning, 0);
}

// ---- HTTPS: Schannel SSPI server TLS, self-signed cert, port 8976 -----------
// Partial / opt-in (default OFF): the certificate is self-signed, so browsers
// warn until the user accepts it; verify the SHA-1 fingerprint shown by
// :airbridge status / https qr out of band. HTTP on 8974 is untouched.
// The same AbConnThread serves TLS connections: AbSendAll/AbRecv route
// through the per-thread TLS context, so the full API + /ws work over HTTPS.
struct Ab477TlsCtx {
    SOCKET s = INVALID_SOCKET;
    CtxtHandle ctx = {};
    bool ctxOk = false;
    SecPkgContext_StreamSizes sizes = {};
    std::string cipher;              // received, not yet decrypted
    std::string plain;               // decrypted, not yet consumed
};
static PCCERT_CONTEXT g_ab477Cert = nullptr;
static CredHandle g_ab477Cred = {};
static bool g_ab477CredOk = false;
static std::wstring g_ab477Fingerprint;
static std::wstring g_ab477HttpsErr;
static volatile LONG g_ab477HttpsThreadRunning = 0;
static std::wstring Ab477CertFingerprint(PCCERT_CONTEXT cert) {
    BYTE hash[32]; DWORD cb = sizeof(hash);
    if (!CertGetCertificateContextProperty(cert, CERT_HASH_PROP_ID, hash, &cb)) return L"";
    std::wstring out;
    for (DWORD i = 0; i < cb; ++i) {
        wchar_t b[8]; swprintf_s(b, L"%s%02X", i ? L":" : L"", hash[i]);
        out += b;
    }
    return out;
}
static bool Ab477EnsureCert() {
    if (g_ab477Cert) return true;
    HCERTSTORE store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0,
                                     CERT_SYSTEM_STORE_CURRENT_USER, L"MY");
    if (!store) { g_ab477HttpsErr = L"cannot open CurrentUser\\My cert store"; return false; }
    // Reuse an unexpired StarDesktop AirBridge cert with a private key.
    // 4.78: prefer one whose SANs cover the current LAN IP + airbridge.local;
    // a pre-4.78 cert without SANs is kept only as fallback if creating a
    // SAN cert fails.
    PCCERT_CONTEXT found = nullptr;
    PCCERT_CONTEXT fallback = nullptr;
    PCCERT_CONTEXT it = nullptr;
    while ((it = CertEnumCertificatesInStore(store, it)) != nullptr) {
        wchar_t subj[256] = {};
        CertGetNameStringW(it, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, subj, 256);
        DWORD cb = 0;
        bool hasKey = CertGetCertificateContextProperty(it, CERT_KEY_PROV_INFO_PROP_ID, nullptr, &cb) && cb > 0;
        if (hasKey && wcsstr(subj, L"StarDesktop AirBridge") &&
            CertVerifyTimeValidity(nullptr, it->pCertInfo) == 0) {
            if (Ab478CertHasSans(it)) {
                found = CertDuplicateCertificateContext(it);
                CertFreeCertificateContext(it);
                break;
            }
            if (!fallback) fallback = CertDuplicateCertificateContext(it);
        }
    }
    if (!found) {
        BYTE nameBuf[512]; DWORD nameCb = sizeof(nameBuf);
        if (!CertStrToNameW(X509_ASN_ENCODING, L"CN=StarDesktop AirBridge", CERT_X500_NAME_STR,
                            nullptr, nameBuf, &nameCb, nullptr)) {
            g_ab477HttpsErr = L"cannot encode certificate subject";
            if (fallback) { found = fallback; fallback = nullptr; }
            else { CertCloseStore(store, 0); return false; }
        } else {
            CERT_NAME_BLOB subject = { nameCb, nameBuf };
            // SAN extension (LAN IP, hostname, airbridge.local, localhost).
            // Key container is named per SAN set so a DHCP IP change creates a
            // fresh keypair instead of clobbering the previous cert's key.
            std::string sanEncoded = Ab478BuildSanExtension();
            std::wstring container = L"StarDesktopAirBridge";
            if (!sanEncoded.empty())
                container += L"-" + StFromUtf8(AbHex(AbSha256Raw(sanEncoded)).substr(0, 8));
            CRYPT_KEY_PROV_INFO kpi = {};
            kpi.pwszContainerName = (LPWSTR)container.c_str();
            kpi.pwszProvName = (LPWSTR)MS_ENHANCED_PROV_W;
            kpi.dwProvType = PROV_RSA_FULL;
            kpi.dwKeySpec = AT_KEYEXCHANGE;
            CRYPT_ALGORITHM_IDENTIFIER sigAlg = {};
            sigAlg.pszObjId = (LPSTR)szOID_RSA_SHA256RSA;
            SYSTEMTIME start, end;
            GetSystemTime(&start); end = start; end.wYear += 5;
            CERT_EXTENSION sanExt = {};
            sanExt.pszObjId = (LPSTR)szOID_SUBJECT_ALT_NAME2;
            sanExt.fCritical = FALSE;
            sanExt.Value.cbData = (DWORD)sanEncoded.size();
            sanExt.Value.pbData = (BYTE*)sanEncoded.data();
            CERT_EXTENSIONS exts = { 1, &sanExt };
            // Resolved dynamically: MSVC SDK spells it CertCreateSelfSignedCertificate,
            // MinGW headers CertCreateSelfSignCertificate; crypt32 exports the former.
            typedef PCCERT_CONTEXT (WINAPI* Ab477CreateSelfSignedFn)(
                HCRYPTPROV, PCERT_NAME_BLOB, DWORD, PCRYPT_KEY_PROV_INFO,
                PCRYPT_ALGORITHM_IDENTIFIER, PSYSTEMTIME, PSYSTEMTIME, PCERT_EXTENSIONS);
            HMODULE crypt32 = LoadLibraryW(L"crypt32.dll");
            Ab477CreateSelfSignedFn createSelfSigned = crypt32
                ? (Ab477CreateSelfSignedFn)GetProcAddress(crypt32, "CertCreateSelfSignedCertificate")
                : nullptr;
            PCCERT_CONTEXT created = createSelfSigned
                ? createSelfSigned(0, &subject, 0, &kpi, &sigAlg, &start, &end,
                                   sanEncoded.empty() ? nullptr : &exts)
                : nullptr;
            if (!created) {
                g_ab477HttpsErr = L"self-signed certificate creation failed (error " +
                                  std::to_wstring(GetLastError()) + L")";
                if (fallback) { found = fallback; fallback = nullptr; }
                else { CertCloseStore(store, 0); return false; }
            } else {
                PCCERT_CONTEXT stored = nullptr;
                if (CertAddCertificateContextToStore(store, created, CERT_STORE_ADD_REPLACE_EXISTING, &stored)) {
                    // Make sure the stored copy points at the key container.
                    CertSetCertificateContextProperty(stored, CERT_KEY_PROV_INFO_PROP_ID, 0, &kpi);
                    found = stored;
                } else found = CertDuplicateCertificateContext(created);
                CertFreeCertificateContext(created);
            }
        }
    }
    if (fallback) CertFreeCertificateContext(fallback);
    CertCloseStore(store, 0);
    g_ab477Cert = found;
    g_ab477Fingerprint = Ab477CertFingerprint(found);
    g_ab477HttpsErr.clear();
    return true;
}
static bool Ab477EnsureCred() {
    if (g_ab477CredOk) return true;
    if (!Ab477EnsureCert()) return false;
    SCHANNEL_CRED sc = {};
    sc.dwVersion = SCHANNEL_CRED_VERSION;
    sc.cCreds = 1;
    sc.paCred = &g_ab477Cert;
    sc.grbitEnabledProtocols = SP_PROT_TLS1_2_SERVER;
#ifdef SP_PROT_TLS1_3_SERVER
    sc.grbitEnabledProtocols |= SP_PROT_TLS1_3_SERVER;
#endif
    TimeStamp ts;
    SECURITY_STATUS st = AcquireCredentialsHandleW(
        nullptr, (SEC_WCHAR*)UNISP_NAME_W, SECPKG_CRED_INBOUND, nullptr, &sc,
        nullptr, nullptr, &g_ab477Cred, &ts);
    if (st != SEC_E_OK) {
        g_ab477HttpsErr = L"Schannel credential failed (0x" +
                          StFromUtf8(AbHex(std::string((const char*)&st, 4))) + L")";
        return false;
    }
    g_ab477CredOk = true;
    return true;
}
static bool Ab477RawSendAll(SOCKET s, const char* p, size_t n) {
    while (n > 0) {
        int r = send(s, p, (int)(n > 65536 ? 65536 : n), 0);
        if (r <= 0) return false;
        p += r; n -= (size_t)r;
    }
    return true;
}
// SSPI accept loop (initial handshake and renegotiation). `in` carries any
// already-received token bytes; unconsumed bytes land in `leftover`.
static bool Ab477TlsAccept(Ab477TlsCtx* t, std::string in, std::string& leftover) {
    leftover.clear();
    bool first = !t->ctxOk;
    char rbuf[16384];
    for (int guard = 0; guard < 64; ++guard) {
        if (in.empty()) {
            int r = recv(t->s, rbuf, sizeof(rbuf), 0);
            if (r <= 0) return false;
            in.append(rbuf, (size_t)r);
        }
        SecBuffer inBufs[2] = {};
        inBufs[0].cbBuffer = (ULONG)in.size();
        inBufs[0].BufferType = SECBUFFER_TOKEN;
        inBufs[0].pvBuffer = in.data();
        inBufs[1].BufferType = SECBUFFER_EMPTY;
        SecBufferDesc inDesc = { SECBUFFER_VERSION, 2, inBufs };
        SecBuffer outBuf = {}; outBuf.BufferType = SECBUFFER_TOKEN;
        SecBufferDesc outDesc = { SECBUFFER_VERSION, 1, &outBuf };
        ULONG attrs = 0; TimeStamp ts;
        SECURITY_STATUS st = AcceptSecurityContext(
            &g_ab477Cred, first ? nullptr : &t->ctx, &inDesc,
            ASC_REQ_SEQUENCE_DETECT | ASC_REQ_REPLAY_DETECT | ASC_REQ_CONFIDENTIALITY |
            ASC_REQ_ALLOCATE_MEMORY | ASC_REQ_STREAM,
            SECURITY_NATIVE_DREP, &t->ctx, &outDesc, &attrs, &ts);
        if (outBuf.pvBuffer) {
            if (outBuf.cbBuffer) Ab477RawSendAll(t->s, (const char*)outBuf.pvBuffer, outBuf.cbBuffer);
            FreeContextBuffer(outBuf.pvBuffer);
        }
        std::string extra;
        if (inBufs[1].BufferType == SECBUFFER_EXTRA && inBufs[1].cbBuffer <= in.size())
            extra = in.substr(in.size() - inBufs[1].cbBuffer);
        if (st == SEC_E_OK) {
            t->ctxOk = true;
            leftover = extra;
            QueryContextAttributesW(&t->ctx, SECPKG_ATTR_STREAM_SIZES, &t->sizes);
            return true;
        }
        if (st == SEC_I_CONTINUE_NEEDED) { first = false; in = extra; continue; }
        if (st == SEC_E_INCOMPLETE_MESSAGE) {
            int r = recv(t->s, rbuf, sizeof(rbuf), 0);
            if (r <= 0) return false;
            in.append(rbuf, (size_t)r);
            continue;
        }
        return false;
    }
    return false;
}
static bool Ab477TlsSend(void* vctx, const char* p, size_t n) {
    Ab477TlsCtx* t = (Ab477TlsCtx*)vctx;
    if (!t || !t->ctxOk) return false;
    size_t maxMsg = t->sizes.cbMaximumMessage ? t->sizes.cbMaximumMessage : 16384;
    while (n > 0) {
        size_t chunk = n > maxMsg ? maxMsg : n;
        std::string buf(t->sizes.cbHeader + chunk + t->sizes.cbTrailer, '\0');
        memcpy(&buf[t->sizes.cbHeader], p, chunk);
        SecBuffer bufs[4] = {};
        bufs[0] = { t->sizes.cbHeader, SECBUFFER_STREAM_HEADER, buf.data() };
        bufs[1] = { (ULONG)chunk, SECBUFFER_DATA, buf.data() + t->sizes.cbHeader };
        bufs[2] = { t->sizes.cbTrailer, SECBUFFER_STREAM_TRAILER,
                    buf.data() + t->sizes.cbHeader + chunk };
        bufs[3] = { 0, SECBUFFER_EMPTY, nullptr };
        SecBufferDesc desc = { SECBUFFER_VERSION, 4, bufs };
        if (EncryptMessage(&t->ctx, 0, &desc, 0) != SEC_E_OK) return false;
        size_t total = bufs[0].cbBuffer + bufs[1].cbBuffer + bufs[2].cbBuffer;
        if (!Ab477RawSendAll(t->s, buf.data(), total)) return false;
        p += chunk; n -= chunk;
    }
    return true;
}
// Returns >0 bytes, 0 on clean close, -2 on recv timeout, -1 on error.
static int Ab477TlsRecv(void* vctx, char* p, int n) {
    Ab477TlsCtx* t = (Ab477TlsCtx*)vctx;
    if (!t || !t->ctxOk) return -1;
    char rbuf[16384];
    for (int guard = 0; guard < 256; ++guard) {
        if (!t->plain.empty()) {
            int take = (int)((size_t)n < t->plain.size() ? (size_t)n : t->plain.size());
            memcpy(p, t->plain.data(), (size_t)take);
            t->plain.erase(0, (size_t)take);
            return take;
        }
        if (t->cipher.empty()) {
            int r = recv(t->s, rbuf, sizeof(rbuf), 0);
            if (r == SOCKET_ERROR && WSAGetLastError() == WSAETIMEDOUT) return -2;
            if (r <= 0) return r == 0 ? 0 : -1;
            t->cipher.append(rbuf, (size_t)r);
        }
        std::string work = t->cipher;
        SecBuffer bufs[4] = {};
        bufs[0] = { (ULONG)work.size(), SECBUFFER_DATA, work.data() };
        bufs[1] = { 0, SECBUFFER_EMPTY, nullptr };
        bufs[2] = { 0, SECBUFFER_EMPTY, nullptr };
        bufs[3] = { 0, SECBUFFER_EMPTY, nullptr };
        SecBufferDesc desc = { SECBUFFER_VERSION, 4, bufs };
        SECURITY_STATUS st = DecryptMessage(&t->ctx, &desc, 0, nullptr);
        if (st == SEC_E_INCOMPLETE_MESSAGE) {
            int r = recv(t->s, rbuf, sizeof(rbuf), 0);
            if (r == SOCKET_ERROR && WSAGetLastError() == WSAETIMEDOUT) return -2;
            if (r <= 0) return r == 0 ? 0 : -1;
            t->cipher.append(rbuf, (size_t)r);
            continue;
        }
        std::string extra;
        for (int i = 0; i < 4; ++i)
            if (bufs[i].BufferType == SECBUFFER_EXTRA && bufs[i].cbBuffer <= work.size())
                extra = work.substr(work.size() - bufs[i].cbBuffer);
        if (st == SEC_I_CONTEXT_EXPIRED) { t->cipher.clear(); return 0; }
        if (st == SEC_I_RENEGOTIATE) {
            t->cipher.clear();
            std::string leftover;
            if (!Ab477TlsAccept(t, extra, leftover)) return -1;
            t->cipher = leftover;
            continue;
        }
        if (st != SEC_E_OK) return -1;
        for (int i = 0; i < 4; ++i)
            if (bufs[i].BufferType == SECBUFFER_DATA && bufs[i].cbBuffer)
                t->plain.append((const char*)bufs[i].pvBuffer, bufs[i].cbBuffer);
        t->cipher = extra;
    }
    return -1;
}
static void Ab477TlsClose(void* vctx) {
    Ab477TlsCtx* t = (Ab477TlsCtx*)vctx;
    if (!t) return;
    if (t->ctxOk) {
        DWORD shutdown = SCHANNEL_SHUTDOWN;
        SecBuffer buf = { sizeof(shutdown), SECBUFFER_TOKEN, &shutdown };
        SecBufferDesc desc = { SECBUFFER_VERSION, 1, &buf };
        if (ApplyControlToken(&t->ctx, &desc) == SEC_E_OK) {
            SecBuffer outBuf = {}; outBuf.BufferType = SECBUFFER_TOKEN;
            SecBufferDesc outDesc = { SECBUFFER_VERSION, 1, &outBuf };
            ULONG attrs = 0; TimeStamp ts;
            if (AcceptSecurityContext(&g_ab477Cred, &t->ctx, nullptr,
                    ASC_REQ_SEQUENCE_DETECT | ASC_REQ_REPLAY_DETECT | ASC_REQ_CONFIDENTIALITY |
                    ASC_REQ_ALLOCATE_MEMORY | ASC_REQ_STREAM,
                    SECURITY_NATIVE_DREP, &t->ctx, &outDesc, &attrs, &ts) >= 0 &&
                outBuf.pvBuffer) {
                if (outBuf.cbBuffer) Ab477RawSendAll(t->s, (const char*)outBuf.pvBuffer, outBuf.cbBuffer);
                FreeContextBuffer(outBuf.pvBuffer);
            }
        }
        DeleteSecurityContext(&t->ctx);
    }
    delete t;
}
struct Ab477HttpsConn { SOCKET s; std::string ip; };
static DWORD WINAPI Ab477HttpsConnThread(LPVOID lp) {
    Ab477HttpsConn* c = (Ab477HttpsConn*)lp;
    SOCKET s = c->s; std::string ip = c->ip; delete c;
    DWORD rto = 15000; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&rto, sizeof(rto));
    Ab477TlsCtx* tls = new Ab477TlsCtx();
    tls->s = s;
    std::string leftover;
    if (!Ab477TlsAccept(tls, "", leftover)) {
        Ab477TlsClose(tls);
        closesocket(s);
        return 0;
    }
    tls->cipher = leftover;
    AbConn* conn = new AbConn{ s, ip, tls };
    return AbConnThread(conn);   // same handler as HTTP; closes socket + TLS
}
static DWORD WINAPI Ab477HttpsThread(LPVOID) {
    WSADATA wd = {};
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) { InterlockedExchange(&g_ab477HttpsThreadRunning, 0); return 0; }
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) { WSACleanup(); InterlockedExchange(&g_ab477HttpsThreadRunning, 0); return 0; }
    int opt = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
    sockaddr_in addr = {}; addr.sin_family = AF_INET; addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(8976);
    if (bind(ls, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR || listen(ls, 16) == SOCKET_ERROR) {
        g_ab477HttpsErr = L"could not bind port 8976";
        closesocket(ls); WSACleanup(); InterlockedExchange(&g_ab477HttpsThreadRunning, 0);
        AbTip(L"AirBridge HTTPS", L"Could not bind port 8976. HTTP on 8974 still works.", 0, false, nullptr, 0, nullptr);
        return 0;
    }
    g_ab477HttpsErr.clear();
    while (AirBridgeRunning() && g_ab477Set.https) {
        fd_set rf; FD_ZERO(&rf); FD_SET(ls, &rf);
        timeval tv = { 0, 200000 };
        if (select(0, &rf, nullptr, nullptr, &tv) <= 0) continue;
        sockaddr_in from = {}; int flen = sizeof(from);
        SOCKET cs = accept(ls, (sockaddr*)&from, &flen);
        if (cs == INVALID_SOCKET) continue;
        char ipbuf[64] = {}; inet_ntop(AF_INET, &from.sin_addr, ipbuf, sizeof(ipbuf));
        if (!AbIsPrivateIp(ipbuf)) { closesocket(cs); continue; }   // LAN only, same as HTTP
        Ab477HttpsConn* conn = new Ab477HttpsConn{ cs, ipbuf };
        HANDLE th = CreateThread(nullptr, 0, Ab477HttpsConnThread, conn, 0, nullptr);
        if (th) CloseHandle(th); else { closesocket(cs); delete conn; }
    }
    closesocket(ls); WSACleanup();
    InterlockedExchange(&g_ab477HttpsThreadRunning, 0);
    return 0;
}
static void Ab477HttpsSync() {
    Ab477EnsureSettings();
    if (!g_ab477Set.https || !AirBridgeRunning()) return;   // listener loop exits on its own
    if (!Ab477EnsureCred()) {
        AbTip(L"AirBridge HTTPS", L"HTTPS could not start: " + g_ab477HttpsErr +
                L". HTTP on 8974 still works.", 0, false, nullptr, 0, nullptr);
        return;
    }
    if (InterlockedCompareExchange(&g_ab477HttpsThreadRunning, 1, 0) != 0) return;
    HANDLE th = CreateThread(nullptr, 0, Ab477HttpsThread, nullptr, 0, nullptr);
    if (th) CloseHandle(th);
    else InterlockedExchange(&g_ab477HttpsThreadRunning, 0);
}
static std::wstring Ab477HttpsStatusLine() {
    Ab477EnsureSettings();
    if (!g_ab477Set.https) return L"";
    if (!g_ab477HttpsErr.empty() && !g_ab477HttpsThreadRunning)
        return L"HTTPS on but not running: " + g_ab477HttpsErr;
    if (g_ab477Fingerprint.empty()) Ab477EnsureCert();
    std::wstring url = L"https://" + DropGetLanIp() + L":8976/";
    return L"HTTPS " + url + (AirBridgeRunning() ? L" (self-signed" : L" (starts with server; self-signed") +
           L", SHA-1 fingerprint " + g_ab477Fingerprint + L", SANs " + Ab478CertSansText() +
           L"; cert download http://" + DropGetLanIp() + L":8974/cert)";
}

// ---- server lifecycle hooks (called from AirBridgeStart/Stop in 4.76) -------
static void Ab477OnServerStart() {
    Ab477EnsureSettings();
    if (g_ab477Set.dragFlyout && !Ab478ServiceMode()) Ab477EnsureDragThread();
    Ab477HttpsSync();
    Ab478OnServerStart();   // 4.78: mDNS responder (opt-in)
    Ab481OnServerStart();   // 4.81: persistent ext tokens + service watcher
}
static void Ab477OnServerStop() {
    Ab481OnServerStop();   // 4.81: flush token last-used
    Ab477CloseAllWs();
    Ab478OnServerStop();
    // Drag + HTTPS + mDNS threads notice AirBridgeRunning()==false and exit.
}

// ---- self-test (pure logic; parent wires the call) ---------------------------
static bool SelfTest477AirBridge(std::wstring& detail) {
    int checks = 0, fails = 0;
    auto ok = [&](bool cond) { ++checks; if (!cond) ++fails; };
    // SHA-1 vectors (RFC 3174)
    ok(AbHex(Ab477Sha1Raw("")) == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    ok(AbHex(Ab477Sha1Raw("abc")) == "a9993e364706816aba3e25717850c26c9cd0d89d");
    ok(AbHex(Ab477Sha1Raw("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")) ==
       "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
    ok(AbHex(Ab477Sha1Raw(std::string(1000000, 'a'))) ==
       "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
    // Base64 vectors (RFC 4648)
    ok(Ab477Base64("") == "");
    ok(Ab477Base64("f") == "Zg==");
    ok(Ab477Base64("fo") == "Zm8=");
    ok(Ab477Base64("foo") == "Zm9v");
    ok(Ab477Base64("foobar") == "Zm9vYmFy");
    // RFC 6455 accept-key example
    ok(Ab477WsAcceptKey("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
    // RFC 6455 masked "Hello" frame decodes
    {
        Ab477WsParser p; std::vector<Ab477WsEvent> ev;
        const char frame[] = { (char)0x81, (char)0x85, (char)0x37, (char)0xfa, (char)0x21,
                               (char)0x3d, (char)0x7f, (char)0x9f, (char)0x4d, (char)0x51, (char)0x58 };
        ok(p.Feed(frame, sizeof(frame), ev));
        ok(ev.size() == 1 && ev[0].opcode == 1 && ev[0].payload == "Hello");
    }
    // Fragmented masked message reassembles; interleaved ping surfaces first
    {
        Ab477WsParser p; std::vector<Ab477WsEvent> ev;
        std::string wire = Ab477WsEncodeFrame(1, "Hel", 0x11223344, false) +
                           Ab477WsEncodeFrame(9, "hi", 0x55667788) +
                           Ab477WsEncodeFrame(0, "lo", 0x99aabbcc, true);
        // feed byte by byte: incremental parsing must hold up
        bool fed = true;
        for (char ch : wire) fed = p.Feed(&ch, 1, ev) && fed;
        ok(fed);
        ok(ev.size() == 2 && ev[0].opcode == 9 && ev[0].payload == "hi" &&
           ev[1].opcode == 1 && ev[1].payload == "Hello");
    }
    // Payload length tiers round-trip (126 and 127 forms), masked
    for (size_t n : { (size_t)0, (size_t)125, (size_t)126, (size_t)300, (size_t)70000 }) {
        std::string payload(n, 'x');
        for (size_t i = 0; i < n; ++i) payload[i] = (char)('a' + (i % 26));
        Ab477WsParser p; std::vector<Ab477WsEvent> ev;
        std::string wire = Ab477WsEncodeFrame(2, payload, 0xdeadbeef);
        ok(p.Feed(wire.data(), wire.size(), ev));
        ok(ev.size() == 1 && ev[0].opcode == 2 && ev[0].payload == payload);
    }
    // Server-style unmasked frame is rejected from a client; close parses
    {
        Ab477WsParser p; std::vector<Ab477WsEvent> ev;
        std::string wire = Ab477WsEncodeFrame(1, "Hello");
        ok(!p.Feed(wire.data(), wire.size(), ev));
        Ab477WsParser p2; std::vector<Ab477WsEvent> ev2;
        std::string closeWire = Ab477WsEncodeFrame(8, std::string("\x03\xe8", 2), 0x01020304);
        ok(p2.Feed(closeWire.data(), closeWire.size(), ev2));
        ok(ev2.size() == 1 && ev2[0].opcode == 8 && ev2[0].payload.size() == 2);
        // fragmented control frame is a protocol error
        Ab477WsParser p3; std::vector<Ab477WsEvent> ev3;
        std::string bad = Ab477WsEncodeFrame(9, "x", 0x01020304, false);
        ok(!p3.Feed(bad.data(), bad.size(), ev3));
    }
    // Drag heuristic decision table (4.78 evidence v2)
    {
        Ab477DragInputs base;
        base.buttonDown = true; base.movedPx = 40; base.heldMs = 300;
        Ab477DragInputs in = base; in.dragImage = true;
        ok(Ab477DragDecision(in));                                   // drag image = strong evidence
        in = base; ok(!Ab477DragDecision(in));                       // no evidence, no flyout
        in = base; in.sourceFileSurface = true; in.sourceAllowlisted = true;
        in.cursorKind = AB477_CUR_NODROP;
        ok(Ab477DragDecision(in));                                   // file surface + no-drop cursor
        in = base; in.sourceFileSurface = true; in.sourceAllowlisted = true;
        ok(!Ab477DragDecision(in));                                  // short file drag, arrow cursor: wait
        in.movedPx = 80; in.heldMs = 500;
        ok(!Ab477DragDecision(in));                                  // 4.77 showed here; v2 demands more
        in.movedPx = 120; in.heldMs = 800;
        ok(Ab477DragDecision(in));                                   // long file-surface drag
        in.cursorKind = AB477_CUR_HAND;
        ok(!Ab477DragDecision(in));                                  // hand cursor = link drag, not files
        in = base; in.sourceFileSurface = true; in.cursorTransition = true;
        ok(Ab477DragDecision(in));                                   // OLE cursor feedback transition
        in = base; in.sourceAllowlisted = true; in.cursorKind = AB477_CUR_NODROP;
        ok(!Ab477DragDecision(in));                                  // generic frame + nodrop, too short
        in.movedPx = 80; in.heldMs = 500;
        ok(Ab477DragDecision(in));                                   // generic frame + feedback + distance
        in = base; in.sourceAllowlisted = true; in.movedPx = 200; in.heldMs = 1000;
        ok(!Ab477DragDecision(in));                                  // generic frame, no feedback: never
        in = base; in.layeredDragImage = true; in.sourceFileSurface = true;
        ok(Ab477DragDecision(in));                                   // layered drag image from file surface
        in = base; in.layeredDragImage = true;
        ok(!Ab477DragDecision(in));                                  // layered window alone: not enough
        in.cursorTransition = true;
        ok(Ab477DragDecision(in));                                   // layered + OLE feedback
        in = base; in.sourceUserAllowed = true; in.cursorKind = AB477_CUR_NODROP;
        ok(Ab477DragDecision(in));                                   // user-allowlisted app + feedback
        in = base; in.sourceUserAllowed = true; in.movedPx = 80; in.heldMs = 500;
        ok(Ab477DragDecision(in));                                   // user-allowlisted app, long drag
        in = base; in.dragImage = true; in.sourceDenied = true;
        ok(!Ab477DragDecision(in));                                  // deny list wins over drag image
        in = base; in.onCaption = true; in.dragImage = true;
        ok(!Ab477DragDecision(in));                                  // window move, never
        in = base; in.dragImage = true; in.cursorKind = AB477_CUR_IBEAM;
        ok(!Ab477DragDecision(in));                                  // text selection
        in = base; in.dragImage = true; in.movedPx = 10;
        ok(!Ab477DragDecision(in));                                  // below threshold
        in = base; in.dragImage = true; in.flyoutVisible = true;
        ok(!Ab477DragDecision(in));                                  // already up
        in = base; in.dragImage = true; in.buttonDown = false;
        ok(!Ab477DragDecision(in));                                  // released
    }
    // Hub settings pure helpers round-trip / validation
    {
        COLORREF c = 0;
        ok(Ab477ParseHexColor("#58a6ff", c) && c == RGB(0x58, 0xa6, 0xff));
        ok(Ab477ParseHexColor("FF8C00", c) && Ab477HexColor(c) == "#ff8c00");
        ok(!Ab477ParseHexColor("#12345", c));
        ok(!Ab477ParseHexColor("#gggggg", c));
        ok(!Ab477ParseHexColor("", c));
        ok(Ab477ParseTheme("dark") == 0 && Ab477ParseTheme("LIGHT") == 1 &&
           Ab477ParseTheme("blue") == -1 && Ab477ParseTheme("") == -1);
        ok(Ab477ValidateHub("#58a6ff", "light", 1));
        ok(Ab477ValidateHub("reset", "", -1));
        ok(!Ab477ValidateHub("red", "", -1));
        ok(!Ab477ValidateHub("", "sepia", -1));
        ok(!Ab477ValidateHub("", "", 2));
    }
    // 4.78 pure logic: P-256 ECDSA/ECDH, AES-GCM, Web Push aes128gcm,
    // VAPID JWT, mDNS packets, SAN/manifest builders, extension token.
    Ab478PureSelfTest(checks, fails);
    {
        // Extension token construction must match the 4.76 session format
        // byte-for-byte so AbSessionVerify accepts /api/ext-pair tokens.
        std::string pure = Ab478TokenMake("s3cret", "dev42", 2000000000);
        ok(pure == AbSessionMake("s3cret", "dev42", 2000000000));
        std::string dev;
        ok(AbSessionVerify("s3cret", pure, 1900000000, dev) && dev == "dev42");
    }
    detail = L"4.77/4.78 AirBridge WS codec, drag-evidence v2, hub, P-256/AES-GCM/"
             L"WebPush/VAPID/mDNS/SAN/PWA pure logic: " +
             std::to_wstring(checks - fails) + L"/" + std::to_wstring(checks) + L" checks";
    return fails == 0;
}

#include "feat_v478_airbridge.h"  // 4.78.0: PWA/push, drag v2, SAN cert, mDNS, service, extension API
