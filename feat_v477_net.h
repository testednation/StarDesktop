#pragma once
// ============================================================================
// 4.77.0 network search + export + indexes (feat_v477_net.h)
// Include AFTER feat_v476_search.h (needs UltraRow / UltraGrepOpts / boolean
// name matcher / GrepSink from feat_v475_search.h and Lower/Trim/FileNameOf/
// StToUtf8/StFromUtf8/UrlEncode/UrlDecode from main.cpp). Self-contained
// otherwise: does NOT depend on feat_v476_airbridge.h or feat_v470_perf.h, so
// it may sit immediately after feat_v476_search.h or after the airbridge
// header. All new symbols are prefixed Net477/Ftp477/Dav477/Ci477/Idx477/
// PdfExp477. No UI, no commands, no settings storage here: the parent wires
// those and calls the APIs below (all blocking; run on a worker thread).
//
// Honest parity labels (see per-section notes for limits):
//   1. FTP search ......... Done (passive, MLSD + LIST fallback, recursive,
//                            optional content grep). FTPS explicit AUTH TLS
//                            and implicit TLS via Schannel: Done as code,
//                            NOT live-tested against a real FTPS server in
//                            this build (syntax-checked only); servers that
//                            require TLS session reuse on the data channel
//                            will fail the data handshake -- reported in
//                            status, never silently downgraded to plain.
//   2. WebDAV search ...... DASL SEARCH (4.78.0) with PROPFIND Depth:1
//                            walk fallback on 400/405/501, over WinInet
//                            (HTTP + HTTPS), Basic auth + Bearer token,
//                            name + optional content grep. OAuth2
//                            device-code + Microsoft Graph search added
//                            in 4.78.0 (section 6) for SharePoint/
//                            OneDrive; no DeltaV.
//   3. PDF export ......... Done (minimal valid PDF 1.4, Helvetica/WinAnsi,
//                            paginated Name/Folder/Size/Modified table).
//   4. Content index ...... Done as an opt-in library (inverted index with
//                            positions, phrase + AND queries, incremental
//                            update/invalidate, own on-disk format below).
//                            Parent decides what to feed it (extracted text)
//                            and when; nothing indexes automatically.
//   5. Central index ...... DataCentral-like LAN server on :8975 serving
//                            JSON from a parent callback, token auth,
//                            private-IP sources only, OFF by default.
//                            4.78.0: TLS listener (integrate header,
//                            self-signed cert, optional pin), shared
//                            full-text endpoint, /admin + token rotation,
//                            multi-host remotes + stale-result cache.
//                            No user accounts; cache is last-result only,
//                            not index replication.
//
// Linker: no new libraries (ws2_32 + wininet already linked; Schannel is
// loaded dynamically from secur32.dll).
// Passwords/tokens are never written to status strings or logs by this file.
//
// 4.78.0 additions (slice B): DASL SEARCH with PROPFIND fallback; content
// index stemming-lite/prefix/fuzzy query, compaction, size cap; central
// index TLS transport hook (listener lives in feat_v477_integrate.h, which
// can call the AirBridge Schannel server helpers), shared full-text
// endpoint, /admin + token rotation, multi-host remotes + stale cache
// (pure parts in feat_v478_net.h); OAuth2 device-code + Microsoft Graph
// search client over WinInet HTTPS. All opt-in / off by default.
// ============================================================================
#include "feat_v478_net.h"   // 4.78.0 pure logic (std-only, host-tested)

// Minimal Schannel/SSPI declarations (ABI-exact, values from the Windows SDK)
// instead of <security.h>/<schannel.h>: security.h pulls in ntsecapi.h whose
// `Network` enumerator collides with devicetopology.h (included by main.cpp
// for endpointvolume.h) under MinGW. Only what the FTPS client uses.
typedef LONG Net477SecStatus;
struct Net477CredHandle { ULONG_PTR dwLower = 0, dwUpper = 0; };
struct Net477CtxtHandle { ULONG_PTR dwLower = 0, dwUpper = 0; };
struct Net477SecBuffer {
    ULONG cbBuffer = 0;
    ULONG BufferType = 0;
    void* pvBuffer = nullptr;
};
struct Net477SecBufferDesc {
    ULONG ulVersion = 0;
    ULONG cBuffers = 0;
    Net477SecBuffer* pBuffers = nullptr;
};
struct Net477StreamSizes {
    ULONG cbHeader = 0, cbTrailer = 0, cbMaximumMessage = 0, cBuffers = 0, cbBlockSize = 0;
};
struct Net477SchannelCred {   // SCHANNEL_CRED layout
    DWORD dwVersion = 4;      // SCHANNEL_CRED_VERSION
    DWORD cCreds = 0;
    void* paCred = nullptr;
    void* hRootStore = nullptr;
    DWORD cMappers = 0;
    void* aphMappers = nullptr;
    DWORD cSupportedAlgs = 0;
    void* palgSupportedAlgs = nullptr;
    DWORD grbitEnabledProtocols = 0;
    DWORD dwMinimumCipherStrength = 0;
    DWORD dwMaximumCipherStrength = 0;
    DWORD dwSessionLifespan = 0;
    DWORD dwFlags = 0;
    DWORD dwCredFormat = 0;
};
// Loaded dynamically from secur32.dll: no new link dependency, and no
// prototype clash if another header (e.g. an AirBridge TLS section) includes
// <security.h> before this one.
static FARPROC Net477SecFn(const char* name) {
    static HMODULE mod = LoadLibraryW(L"secur32.dll");
    return mod ? GetProcAddress(mod, name) : nullptr;
}
typedef Net477SecStatus (WINAPI* Net477FnAcquireCredW)(void*, wchar_t*, ULONG, void*,
    void*, void*, void*, Net477CredHandle*, void*);
typedef Net477SecStatus (WINAPI* Net477FnFreeCred)(Net477CredHandle*);
typedef Net477SecStatus (WINAPI* Net477FnInitCtxW)(Net477CredHandle*, Net477CtxtHandle*,
    wchar_t*, ULONG, ULONG, ULONG, Net477SecBufferDesc*, ULONG, Net477CtxtHandle*,
    Net477SecBufferDesc*, ULONG*, void*);
typedef Net477SecStatus (WINAPI* Net477FnDeleteCtx)(Net477CtxtHandle*);
typedef Net477SecStatus (WINAPI* Net477FnQueryCtxW)(Net477CtxtHandle*, ULONG, void*);
typedef Net477SecStatus (WINAPI* Net477FnFreeBuf)(void*);
typedef Net477SecStatus (WINAPI* Net477FnCryptMsg)(Net477CtxtHandle*, ULONG,
    Net477SecBufferDesc*, ULONG);
typedef Net477SecStatus (WINAPI* Net477FnDecryptMsg)(Net477CtxtHandle*,
    Net477SecBufferDesc*, ULONG, ULONG*);
static Net477SecStatus Net477AcquireCredentialsHandleW(void* a, wchar_t* b, ULONG c,
    void* d, void* e, void* f, void* g, Net477CredHandle* h, void* i) {
    auto fn = (Net477FnAcquireCredW)Net477SecFn("AcquireCredentialsHandleW");
    return fn ? fn(a, b, c, d, e, f, g, h, i) : (Net477SecStatus)0x80090304L;
}
static Net477SecStatus Net477FreeCredentialsHandle(Net477CredHandle* h) {
    auto fn = (Net477FnFreeCred)Net477SecFn("FreeCredentialsHandle");
    return fn ? fn(h) : (Net477SecStatus)0x80090304L;
}
static Net477SecStatus Net477InitializeSecurityContextW(Net477CredHandle* a,
    Net477CtxtHandle* b, wchar_t* c, ULONG d, ULONG e, ULONG f,
    Net477SecBufferDesc* g, ULONG h, Net477CtxtHandle* i, Net477SecBufferDesc* j,
    ULONG* k, void* l) {
    auto fn = (Net477FnInitCtxW)Net477SecFn("InitializeSecurityContextW");
    return fn ? fn(a, b, c, d, e, f, g, h, i, j, k, l) : (Net477SecStatus)0x80090304L;
}
static Net477SecStatus Net477DeleteSecurityContext(Net477CtxtHandle* h) {
    auto fn = (Net477FnDeleteCtx)Net477SecFn("DeleteSecurityContext");
    return fn ? fn(h) : (Net477SecStatus)0x80090304L;
}
static Net477SecStatus Net477QueryContextAttributesW(Net477CtxtHandle* h, ULONG a, void* b) {
    auto fn = (Net477FnQueryCtxW)Net477SecFn("QueryContextAttributesW");
    return fn ? fn(h, a, b) : (Net477SecStatus)0x80090304L;
}
static Net477SecStatus Net477FreeContextBuffer(void* p) {
    auto fn = (Net477FnFreeBuf)Net477SecFn("FreeContextBuffer");
    return fn ? fn(p) : (Net477SecStatus)0x80090304L;
}
static Net477SecStatus Net477EncryptMessage(Net477CtxtHandle* h, ULONG q,
    Net477SecBufferDesc* d, ULONG seq) {
    auto fn = (Net477FnCryptMsg)Net477SecFn("EncryptMessage");
    return fn ? fn(h, q, d, seq) : (Net477SecStatus)0x80090304L;
}
static Net477SecStatus Net477DecryptMessage(Net477CtxtHandle* h, Net477SecBufferDesc* d,
    ULONG seq, ULONG* q) {
    auto fn = (Net477FnDecryptMsg)Net477SecFn("DecryptMessage");
    return fn ? fn(h, d, seq, q) : (Net477SecStatus)0x80090304L;
}
#ifndef SECBUFFER_VERSION
#define SECBUFFER_VERSION 0
#define SECBUFFER_EMPTY 0
#define SECBUFFER_DATA 1
#define SECBUFFER_TOKEN 2
#define SECBUFFER_EXTRA 5
#define SECBUFFER_STREAM_TRAILER 6
#define SECBUFFER_STREAM_HEADER 7
#define SECURITY_NATIVE_DREP 0x00000010
#define SECPKG_CRED_OUTBOUND 0x00000002
#define SECPKG_ATTR_STREAM_SIZES 4
#define ISC_REQ_REPLAY_DETECT 0x00000004
#define ISC_REQ_SEQUENCE_DETECT 0x00000008
#define ISC_REQ_CONFIDENTIALITY 0x00000010
#define ISC_REQ_ALLOCATE_MEMORY 0x00000100
#define ISC_REQ_STREAM 0x00008000
#endif
#ifndef SP_PROT_TLS1_2_CLIENT
#define SP_PROT_TLS1_2_CLIENT 0x00000800
#define SP_PROT_TLS1_3_CLIENT 0x00002000
#define SCH_CRED_NO_DEFAULT_CREDS 0x00000010
#define SCH_CRED_AUTO_CRED_VALIDATION 0x00000020
#endif
#ifndef SCH_CRED_MANUAL_CRED_VALIDATION
#define SCH_CRED_MANUAL_CRED_VALIDATION 0x00000008
#endif
#ifndef SECPKG_ATTR_REMOTE_CERT_CONTEXT
#define SECPKG_ATTR_REMOTE_CERT_CONTEXT 0x53
#endif

// ------------------------------------------------------------------ common
static bool Net477Cancelled(volatile LONG* cancelFlag) {
    return cancelFlag && InterlockedCompareExchange(cancelFlag, 0, 0) != 0;
}
// Case-insensitive boolean name matcher (same query language as UltraSearch:
// AND/OR/NOT/parentheses/quoted terms/wildcards). Empty query matches all.
struct Net477NameMatcher {
    BoolNode node;
    bool empty = true;
    bool ok = true;
    void Init(const std::wstring& q) {
        empty = Trim(q).empty();
        ok = BoolParseQuery(q, node);
        BoolLowerTerms(node);
    }
    bool Match(const std::wstring& name) const {
        if (empty) return true;
        return BoolEvalNode(node, Lower(name), false);
    }
};
// Extension (with dot, lower-case) for '/'-separated remote paths; ExtOf()
// stops at '\\' only, so "dir.name/file" would misreport.
static std::wstring Net477ExtOf(const std::wstring& p) {
    size_t slash = p.find_last_of(L"/\\");
    size_t dot = p.find_last_of(L'.');
    if (dot == std::wstring::npos) return L"";
    if (slash != std::wstring::npos && dot < slash) return L"";
    if (dot + 1 >= p.size()) return L"";
    return Lower(p.substr(dot));
}
static std::wstring Net477BaseName(const std::wstring& p) {
    std::wstring s = p;
    while (!s.empty() && (s.back() == L'/' || s.back() == L'\\')) s.pop_back();
    size_t i = s.find_last_of(L"/\\");
    return i == std::wstring::npos ? s : s.substr(i + 1);
}
static std::wstring Net477ParentPath(const std::wstring& p) {
    std::wstring s = p;
    while (!s.empty() && (s.back() == L'/' || s.back() == L'\\')) s.pop_back();
    size_t i = s.find_last_of(L"/\\");
    if (i == std::wstring::npos) return L"";
    if (i == 0) return L"/";
    return s.substr(0, i);
}
// FILETIME (100 ns since 1601, UltraRow::mtime convention) from civil time.
// utc=true: fields are UTC (MLSD modify=, WebDAV getlastmodified).
// utc=false: fields are local wall time (LIST output, DOS listings).
static ULONGLONG Net477FileTimeFromCivil(int y, int mo, int d, int h, int mi, int s, bool utc) {
    if (y < 1601 || y > 30827 || mo < 1 || mo > 12 || d < 1 || d > 31) return 0;
    SYSTEMTIME st = {};
    st.wYear = (WORD)y; st.wMonth = (WORD)mo; st.wDay = (WORD)d;
    st.wHour = (WORD)h; st.wMinute = (WORD)mi; st.wSecond = (WORD)s;
    FILETIME ft = {};
    if (utc) {
        if (!SystemTimeToFileTime(&st, &ft)) return 0;
    } else {
        FILETIME local = {};
        if (!SystemTimeToFileTime(&st, &local)) return 0;
        if (!LocalFileTimeToFileTime(&local, &ft)) ft = local;
    }
    return ((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
}
static ULONGLONG Net477FileTimeFromUnix(long long unixSec) {
    if (unixSec < 0) return 0;
    return (ULONGLONG)(unixSec + 11644473600LL) * 10000000ULL;
}
static std::wstring Net477FmtFileTime(ULONGLONG ft64) {   // local, like UltraFmtFileTime
    if (!ft64) return L"-";
    FILETIME ft = { (DWORD)(ft64 & 0xFFFFFFFFu), (DWORD)(ft64 >> 32) };
    SYSTEMTIME ut = {}, lt = {};
    if (!FileTimeToSystemTime(&ft, &ut) || !SystemTimeToTzSpecificLocalTime(nullptr, &ut, &lt))
        return L"-";
    wchar_t b[32];
    swprintf_s(b, L"%04d-%02d-%02d %02d:%02d", lt.wYear, lt.wMonth, lt.wDay, lt.wHour, lt.wMinute);
    return b;
}
static std::wstring Net477FmtSize(ULONGLONG n, bool isDir) {
    if (isDir) return L"<DIR>";
    wchar_t b[40];
    if (n < 1024) swprintf_s(b, L"%llu B", n);
    else if (n < 1024ULL * 1024) swprintf_s(b, L"%.1f KB", n / 1024.0);
    else if (n < 1024ULL * 1024 * 1024) swprintf_s(b, L"%.1f MB", n / 1048576.0);
    else swprintf_s(b, L"%.2f GB", n / 1073741824.0);
    return b;
}
// Text-like test for content grep (reuses the 4.75 extension list).
static bool Net477TextLike(const std::wstring& name) { return UltraEntryTexty(name, false); }
// Decode remote bytes as UTF-8; if that yields replacement chars for a
// mostly-ASCII string the server probably sent a legacy codepage -- fall
// back to the system ANSI codepage so names stay readable.
static std::wstring Net477DecodeRemote(const std::string& s) {
    if (s.empty()) return L"";
    std::wstring w = StFromUtf8(s);
    bool bad = false;
    for (wchar_t c : w) if (c == 0xFFFD) { bad = true; break; }
    if (!bad) return w;
    int n = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return w;
    std::wstring a((size_t)n, L'\0');
    MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), &a[0], n);
    return a;
}
static std::string Net477TrimA(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
static std::string Net477LowerA(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    return s;
}
// Constant-time equality (tokens). Length difference is folded in, the loop
// always runs over the longer input.
static bool Net477ConstTimeEq(const std::string& a, const std::string& b) {
    size_t n = a.size() > b.size() ? a.size() : b.size();
    unsigned diff = (unsigned)(a.size() ^ b.size());
    for (size_t i = 0; i < n; ++i) {
        unsigned ca = i < a.size() ? (unsigned char)a[i] : 0;
        unsigned cb = i < b.size() ? (unsigned char)b[i] : 0;
        diff |= ca ^ cb;
    }
    return diff == 0;
}
// Private / loopback / link-local IPv4 check (central-index + LAN policy).
static bool Net477IsPrivateIp(const std::string& ip) {
    unsigned a = 0, b = 0, c = 0, d = 0;
    if (sscanf_s(ip.c_str(), "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return false;
    if (a > 255 || b > 255 || c > 255 || d > 255) return false;
    return a == 10 || a == 127 || (a == 172 && b >= 16 && b <= 31) ||
           (a == 192 && b == 168) || (a == 169 && b == 254) || a == 0;
}
static bool Net477WsaEnsure() {
    static volatile LONG done = 0;
    if (InterlockedCompareExchange(&done, 1, 0) == 0) {
        WSADATA wd = {};
        if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) {
            InterlockedExchange(&done, 0);
            return false;
        }
        // Intentionally never WSACleanup: process-lifetime, like AirBridge's
        // per-thread startup but without refcount races between our threads.
    }
    return true;
}

// ------------------------------------------------- socket + optional Schannel
// One blocking TCP connection, plain or TLS (Schannel client, TLS 1.2+,
// automatic certificate validation against the system store + host name).
struct Net477Sock {
    SOCKET s = INVALID_SOCKET;
    bool tls = false;
    bool haveCred = false, haveCtx = false;
    Net477CredHandle cred = {};
    Net477CtxtHandle ctx = {};
    Net477StreamSizes sizes = {};
    std::string encIn;     // encrypted bytes not yet fed to DecryptMessage
    std::string plainIn;   // decrypted bytes not yet handed to the caller
    bool peerClosed = false;
    int timeoutMs = 15000;
    std::wstring tlsHost;   // for renegotiation (target name must stay set)
    // 4.78.0: manual cert validation for the LAN central index, whose server
    // cert is self-signed (same cert as AirBridge HTTPS). The token + the
    // server's private-IP check remain the auth; callers should pin the
    // fingerprint via PeerCertSha1Hex when one is configured. Never set
    // this for internet endpoints (Graph/DAV keep automatic validation).
    bool tlsManualValidation = false;

    ~Net477Sock() { Close(); }
    Net477Sock() = default;
    Net477Sock(const Net477Sock&) = delete;
    Net477Sock& operator=(const Net477Sock&) = delete;

    void Close() {
        if (haveCtx) { Net477DeleteSecurityContext(&ctx); haveCtx = false; }
        if (haveCred) { Net477FreeCredentialsHandle(&cred); haveCred = false; }
        if (s != INVALID_SOCKET) { closesocket(s); s = INVALID_SOCKET; }
        tls = false; encIn.clear(); plainIn.clear(); peerClosed = false;
    }
    bool Connected() const { return s != INVALID_SOCKET; }

    // Resolve + connect (IPv4/IPv6), connect timeout via select, then
    // SO_RCVTIMEO/SO_SNDTIMEO for every later operation.
    bool Connect(const std::wstring& host, int port, int timeoutMsIn, std::wstring& status) {
        Close();
        timeoutMs = timeoutMsIn > 0 ? timeoutMsIn : 15000;
        if (!Net477WsaEnsure()) { status = L"Winsock unavailable"; return false; }
        addrinfoW hints = {};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;
        addrinfoW* res = nullptr;
        wchar_t portStr[16];
        swprintf_s(portStr, L"%d", port);
        if (GetAddrInfoW(host.c_str(), portStr, &hints, &res) != 0 || !res) {
            status = L"Cannot resolve host " + host;
            if (res) FreeAddrInfoW(res);
            return false;
        }
        bool ok = false;
        for (addrinfoW* ai = res; ai && !ok; ai = ai->ai_next) {
            SOCKET cs = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
            if (cs == INVALID_SOCKET) continue;
            u_long nb = 1;
            ioctlsocket(cs, FIONBIO, &nb);
            int cr = connect(cs, ai->ai_addr, (int)ai->ai_addrlen);
            if (cr == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) {
                fd_set wf; FD_ZERO(&wf); FD_SET(cs, &wf);
                timeval tv = { timeoutMs / 1000, (timeoutMs % 1000) * 1000 };
                if (select(0, nullptr, &wf, nullptr, &tv) > 0) {
                    int err = 0; int elen = sizeof(err);
                    if (getsockopt(cs, SOL_SOCKET, SO_ERROR, (char*)&err, &elen) == 0 && err == 0)
                        cr = 0;
                }
            }
            if (cr != 0) { closesocket(cs); continue; }
            nb = 0;
            ioctlsocket(cs, FIONBIO, &nb);
            DWORD to = (DWORD)timeoutMs;
            setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof(to));
            setsockopt(cs, SOL_SOCKET, SO_SNDTIMEO, (const char*)&to, sizeof(to));
            int one = 1;
            setsockopt(cs, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof(one));
            s = cs;
            ok = true;
        }
        FreeAddrInfoW(res);
        if (!ok) status = L"Cannot connect to " + host + L":" + std::to_wstring(port);
        return ok;
    }

    bool SendRawAll(const char* data, size_t len) {
        size_t sent = 0;
        while (sent < len) {
            int n = send(s, data + sent, (int)imin((size_t)0x40000000, len - sent), 0);
            if (n <= 0) return false;
            sent += (size_t)n;
        }
        return true;
    }
    // >0 bytes, 0 = orderly EOF, -1 = error/timeout.
    int RecvRawSome(char* buf, size_t cap) {
        int n = recv(s, buf, (int)imin((size_t)0x40000000, cap), 0);
        if (n > 0) return n;
        if (n == 0) return 0;
        return -1;
    }

    // Schannel client handshake. extraIn: bytes already read past the point
    // where TLS starts (usually empty); leftover encrypted bytes land in
    // encIn. Also used for renegotiation (haveCtx already true).
    bool TlsHandshake(const std::wstring& hostIn, std::wstring& status) {
        if (!hostIn.empty()) tlsHost = hostIn;
        const std::wstring& host = tlsHost;
        if (!haveCred) {
            Net477SchannelCred sc = {};
            // dwVersion preset to SCHANNEL_CRED_VERSION (4)
            sc.grbitEnabledProtocols = SP_PROT_TLS1_2_CLIENT;
sc.grbitEnabledProtocols |= SP_PROT_TLS1_3_CLIENT;
            sc.dwFlags = (tlsManualValidation ? SCH_CRED_MANUAL_CRED_VALIDATION
                                              : SCH_CRED_AUTO_CRED_VALIDATION) |
                         SCH_CRED_NO_DEFAULT_CREDS;
            Net477SecStatus ss = Net477AcquireCredentialsHandleW(
                nullptr, (wchar_t*)L"Microsoft Unified Security Protocol Provider", SECPKG_CRED_OUTBOUND,
                nullptr, &sc, nullptr, nullptr, &cred, nullptr);
            if (ss != SEC_E_OK) {
                status = L"Schannel credential failed (0x" +
                         std::to_wstring((unsigned)ss) + L")";
                return false;
            }
            haveCred = true;
        }
        const DWORD req = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT |
                          ISC_REQ_CONFIDENTIALITY | ISC_REQ_ALLOCATE_MEMORY |
                          ISC_REQ_STREAM;
        std::string inBuf = encIn;
        encIn.clear();
        bool first = !haveCtx;
        for (int iter = 0; iter < 64; ++iter) {
            Net477SecBuffer inBufs[2] = {};
            inBufs[0].BufferType = SECBUFFER_TOKEN;
            inBufs[0].pvBuffer = inBuf.empty() ? nullptr : (void*)inBuf.data();
            inBufs[0].cbBuffer = (unsigned long)inBuf.size();
            inBufs[1].BufferType = SECBUFFER_EMPTY;
            Net477SecBufferDesc inDesc = { SECBUFFER_VERSION, 2, inBufs };
            Net477SecBuffer outBuf = {};
            outBuf.BufferType = SECBUFFER_TOKEN;
            Net477SecBufferDesc outDesc = { SECBUFFER_VERSION, 1, &outBuf };
            DWORD attrs = 0;
            Net477SecStatus ss = Net477InitializeSecurityContextW(
                &cred, first ? nullptr : &ctx, (wchar_t*)host.c_str(), req,
                0, SECURITY_NATIVE_DREP, first ? nullptr : &inDesc, 0,
                &ctx, &outDesc, &attrs, nullptr);
            first = false;
            if (ss == SEC_E_INCOMPLETE_MESSAGE) {
                char tmp[16384];
                int n = RecvRawSome(tmp, sizeof(tmp));
                if (n <= 0) { status = L"TLS handshake: connection closed"; return false; }
                inBuf.append(tmp, (size_t)n);
                continue;
            }
            if (outBuf.pvBuffer && outBuf.cbBuffer > 0) {
                bool sent = SendRawAll((const char*)outBuf.pvBuffer, outBuf.cbBuffer);
                Net477FreeContextBuffer(outBuf.pvBuffer);
                if (!sent) { status = L"TLS handshake: send failed"; return false; }
            }
            // Preserve any bytes Schannel did not consume.
            std::string extra;
            if (inBufs[1].BufferType == SECBUFFER_EXTRA && inBufs[1].cbBuffer > 0 &&
                inBufs[1].cbBuffer <= inBuf.size())
                extra = inBuf.substr(inBuf.size() - inBufs[1].cbBuffer);
            if (ss == SEC_E_OK) {
                haveCtx = true;
                encIn = extra;
                if (Net477QueryContextAttributesW(&ctx, SECPKG_ATTR_STREAM_SIZES, &sizes) != SEC_E_OK) {
                    status = L"TLS stream sizes unavailable";
                    return false;
                }
                tls = true;
                return true;
            }
            if (ss == SEC_I_CONTINUE_NEEDED) {
                inBuf = extra;
                if (inBuf.empty()) {
                    char tmp[16384];
                    int n = RecvRawSome(tmp, sizeof(tmp));
                    if (n <= 0) { status = L"TLS handshake: connection closed"; return false; }
                    inBuf.append(tmp, (size_t)n);
                }
                continue;
            }
            wchar_t b[96];
            swprintf_s(b, L"TLS handshake failed (0x%08X)%s", (unsigned)ss,
                       ss == SEC_E_CERT_EXPIRED ? L": certificate expired" :
                       ss == SEC_E_UNTRUSTED_ROOT ? L": untrusted certificate" :
                       ss == SEC_E_WRONG_PRINCIPAL ? L": certificate name mismatch" : L"");
            status = b;
            return false;
        }
        status = L"TLS handshake did not converge";
        return false;
    }
    bool StartTls(const std::wstring& host, std::wstring& status) {
        if (tls) return true;
        return TlsHandshake(host, status);
    }
    // SHA-1 fingerprint (hex, no separators) of the peer certificate after
    // a TLS handshake, or "" when unavailable. crypt32 is resolved
    // dynamically (CERT_HASH_PROP_ID = 3); no wincrypt.h needed here.
    std::wstring PeerCertSha1Hex() {
        if (!tls || !haveCtx) return L"";
        void* cert = nullptr;
        if (Net477QueryContextAttributesW(&ctx, SECPKG_ATTR_REMOTE_CERT_CONTEXT,
                                          &cert) != SEC_E_OK || !cert)
            return L"";
        std::wstring out;
        HMODULE crypt32 = LoadLibraryW(L"crypt32.dll");
        typedef BOOL(WINAPI * GetPropFn)(const void*, DWORD, void*, DWORD*);
        typedef BOOL(WINAPI * FreeCertFn)(const void*);
        GetPropFn getProp = crypt32 ? (GetPropFn)GetProcAddress(
                                          crypt32, "CertGetCertificateContextProperty")
                                    : nullptr;
        FreeCertFn freeCert = crypt32 ? (FreeCertFn)GetProcAddress(
                                            crypt32, "CertFreeCertificateContext")
                                      : nullptr;
        if (getProp) {
            BYTE hash[32];
            DWORD cb = sizeof(hash);
            if (getProp(cert, 3 /*CERT_HASH_PROP_ID*/, hash, &cb)) {
                static const wchar_t* hex = L"0123456789abcdef";
                for (DWORD i = 0; i < cb && i < sizeof(hash); ++i) {
                    out += hex[hash[i] >> 4];
                    out += hex[hash[i] & 15];
                }
            }
        }
        if (freeCert) freeCert(cert);
        return out;
    }

    bool SendAll(const char* data, size_t len) {
        if (!tls) return SendRawAll(data, len);
        size_t off = 0;
        while (off < len) {
            size_t chunk = imin(len - off, (size_t)sizes.cbMaximumMessage);
            std::string msg;
            msg.resize((size_t)sizes.cbHeader + chunk + sizes.cbTrailer);
            Net477SecBuffer bufs[4] = {};
            bufs[0].BufferType = SECBUFFER_STREAM_HEADER;
            bufs[0].pvBuffer = &msg[0];
            bufs[0].cbBuffer = sizes.cbHeader;
            bufs[1].BufferType = SECBUFFER_DATA;
            bufs[1].pvBuffer = &msg[sizes.cbHeader];
            bufs[1].cbBuffer = (unsigned long)chunk;
            memcpy(bufs[1].pvBuffer, data + off, chunk);
            bufs[2].BufferType = SECBUFFER_STREAM_TRAILER;
            bufs[2].pvBuffer = &msg[(size_t)sizes.cbHeader + chunk];
            bufs[2].cbBuffer = sizes.cbTrailer;
            bufs[3].BufferType = SECBUFFER_EMPTY;
            Net477SecBufferDesc desc = { SECBUFFER_VERSION, 4, bufs };
            if (Net477EncryptMessage(&ctx, 0, &desc, 0) != SEC_E_OK) return false;
            size_t total = (size_t)bufs[0].cbBuffer + bufs[1].cbBuffer + bufs[2].cbBuffer;
            if (!SendRawAll(msg.data(), total)) return false;
            off += chunk;
        }
        return true;
    }
    bool SendAll(const std::string& s) { return SendAll(s.data(), s.size()); }

    // >0 bytes, 0 = EOF, -1 = error/timeout.
    int RecvSome(char* buf, size_t cap) {
        if (!tls) return RecvRawSome(buf, cap);
        for (;;) {
            if (!plainIn.empty()) {
                size_t n = imin(cap, plainIn.size());
                memcpy(buf, plainIn.data(), n);
                plainIn.erase(0, n);
                return (int)n;
            }
            if (peerClosed) return 0;
            if (encIn.empty()) {
                char tmp[32768];
                int n = RecvRawSome(tmp, sizeof(tmp));
                if (n == 0) { peerClosed = true; return 0; }
                if (n < 0) return -1;
                encIn.append(tmp, (size_t)n);
            }
            Net477SecBuffer bufs[4] = {};
            bufs[0].BufferType = SECBUFFER_DATA;
            bufs[0].pvBuffer = (void*)encIn.data();
            bufs[0].cbBuffer = (unsigned long)encIn.size();
            for (int i = 1; i < 4; ++i) bufs[i].BufferType = SECBUFFER_EMPTY;
            Net477SecBufferDesc desc = { SECBUFFER_VERSION, 4, bufs };
            Net477SecStatus ss = Net477DecryptMessage(&ctx, &desc, 0, nullptr);
            if (ss == SEC_E_INCOMPLETE_MESSAGE) {
                char tmp[32768];
                int n = RecvRawSome(tmp, sizeof(tmp));
                if (n == 0) { peerClosed = true; return 0; }
                if (n < 0) return -1;
                encIn.append(tmp, (size_t)n);
                continue;
            }
            std::string plain, extra;
            for (int i = 0; i < 4; ++i) {
                if (bufs[i].BufferType == SECBUFFER_DATA && bufs[i].cbBuffer > 0)
                    plain.assign((const char*)bufs[i].pvBuffer, bufs[i].cbBuffer);
                else if (bufs[i].BufferType == SECBUFFER_EXTRA && bufs[i].cbBuffer > 0 &&
                         bufs[i].cbBuffer <= encIn.size())
                    extra = encIn.substr(encIn.size() - bufs[i].cbBuffer);
            }
            if (ss == SEC_E_OK || ss == SEC_I_CONTEXT_EXPIRED || ss == SEC_I_RENEGOTIATE) {
                encIn = extra;
                plainIn += plain;
                if (ss == SEC_I_CONTEXT_EXPIRED) peerClosed = true;
                if (ss == SEC_I_RENEGOTIATE) {
                    std::wstring st;
                    // encIn holds the renegotiation token; handshake consumes it.
                    if (!TlsHandshake(L"", st)) return plainIn.empty() ? -1 : RecvSome(buf, cap);
                }
                continue;
            }
            return -1;
        }
    }
};

// ============================================================================
// 1. FTP / FTPS search (passive mode)
// ============================================================================
struct Ftp477Config {
    std::wstring host;
    int port = 21;
    std::wstring user;            // empty -> "anonymous"
    std::wstring pass;            // never logged / never put in status
    std::wstring root = L"/";     // remote directory to start from
    bool useTls = false;          // explicit AUTH TLS (FTPS)
    bool implicitTls = false;     // TLS from the first byte (usually :990)
    bool contentSearch = false;   // RETR text-like files and grep them
    ULONGLONG maxContentBytes = 8ULL * 1024 * 1024;  // per-file grep cap
    int maxEntries = 20000;       // total directory entries visited
    int maxDepth = 12;
    int maxResults = 5000;
    int timeoutMs = 15000;
    UltraGrepOpts grepOpts;
};
struct Net477Result { UltraRow row; };   // (kept for parent-side symmetry)

struct Ftp477Entry {
    std::wstring name;
    bool isDir = false;
    bool isLink = false;
    ULONGLONG size = 0;
    ULONGLONG mtime = 0;          // FILETIME, 0 = unknown
    bool statLoaded = false;
};

// ---- pure parsers (self-tested, no network) --------------------------------
// "227 Entering Passive Mode (192,168,1,5,19,136)." -> host + port.
static bool Ftp477ParsePasv(const std::string& reply, std::string& hostOut, int& portOut) {
    size_t open = reply.rfind('(');
    size_t close = reply.rfind(')');
    if (open == std::string::npos || close == std::string::npos || close <= open) return false;
    int v[6] = {};
    const char* p = reply.c_str() + open + 1;
    for (int i = 0; i < 6; ++i) {
        char* end = nullptr;
        long n = strtol(p, &end, 10);
        if (end == p || n < 0 || n > 255) return false;
        v[i] = (int)n;
        p = end;
        if (i < 5) {
            if (*p != ',') return false;
            ++p;
        }
    }
    char b[32];
    sprintf_s(b, "%d.%d.%d.%d", v[0], v[1], v[2], v[3]);
    hostOut = b;
    portOut = v[4] * 256 + v[5];
    return portOut > 0;
}
// "229 Entering Extended Passive Mode (|||6446|)" -> port (host = control host).
static bool Ftp477ParseEpsv(const std::string& reply, int& portOut) {
    size_t open = reply.rfind('(');
    size_t close = reply.rfind(')');
    if (open == std::string::npos || close == std::string::npos || close <= open + 4)
        return false;
    std::string inside = reply.substr(open + 1, close - open - 1);   // |||port|
    if (inside.size() < 5) return false;
    char delim = inside[0];
    if (inside[1] != delim || inside[2] != delim || inside.back() != delim) return false;
    std::string num = inside.substr(3, inside.size() - 4);
    if (num.empty()) return false;
    for (char c : num) if (c < '0' || c > '9') return false;
    portOut = atoi(num.c_str());
    return portOut > 0 && portOut < 65536;
}
static int Ftp477MonthFromName(const std::wstring& m) {
    static const wchar_t* names[] = { L"jan", L"feb", L"mar", L"apr", L"may", L"jun",
                                      L"jul", L"aug", L"sep", L"oct", L"nov", L"dec" };
    std::wstring l = Lower(m.substr(0, 3));
    for (int i = 0; i < 12; ++i) if (l == names[i]) return i + 1;
    return 0;
}
// Split off the first whitespace-delimited field; rest keeps inner spaces.
static bool Ftp477NextField(const std::wstring& s, size_t& pos, std::wstring& field) {
    while (pos < s.size() && (s[pos] == L' ' || s[pos] == L'\t')) ++pos;
    if (pos >= s.size()) return false;
    size_t start = pos;
    while (pos < s.size() && s[pos] != L' ' && s[pos] != L'\t') ++pos;
    field = s.substr(start, pos - start);
    return true;
}
// One LIST line, Unix ("-rw-r--r-- 1 owner group 1234 Jan  2  2024 name with
// spaces", "lrwxrwxrwx ... link -> target", "drwxr-xr-x ... dir") or DOS
// ("01-02-24  03:04PM       <DIR>          dirname" / size instead of <DIR>).
// Returns false for "total N" and unparseable lines. LIST times are server
// local time with no year for recent files (current year assumed, rolled
// back a year if that lands >1 day in the future -- the Unix convention).
static bool Ftp477ParseListLine(const std::wstring& lineIn, Ftp477Entry& out) {
    out = Ftp477Entry();
    std::wstring line = Trim(lineIn);
    if (line.empty()) return false;
    if (Lower(line).rfind(L"total ", 0) == 0) return false;
    // DOS format: MM-DD-YY[YY] hh:mmAM|PM <DIR>|size name
    if (line.size() > 20 && iswdigit(line[0]) && iswdigit(line[1]) && line[2] == L'-') {
        size_t pos = 0;
        std::wstring date, time, sizeTok;
        if (!Ftp477NextField(line, pos, date) || !Ftp477NextField(line, pos, time) ||
            !Ftp477NextField(line, pos, sizeTok))
            return false;
        int mo = 0, d = 0, y = 0;
        if (swscanf_s(date.c_str(), L"%d-%d-%d", &mo, &d, &y) != 3) return false;
        if (y < 100) y += (y >= 80 ? 1900 : 2000);
        int hh = 0, mm = 0;
        if (swscanf_s(time.c_str(), L"%d:%d", &hh, &mm) != 2) return false;
        std::wstring lt = Lower(time);
        if (lt.find(L"pm") != std::wstring::npos && hh < 12) hh += 12;
        if (lt.find(L"am") != std::wstring::npos && hh == 12) hh = 0;
        while (pos < line.size() && (line[pos] == L' ' || line[pos] == L'\t')) ++pos;
        if (pos >= line.size()) return false;
        out.name = line.substr(pos);
        out.isDir = Lower(sizeTok) == L"<dir>";
        out.size = out.isDir ? 0 : _wcstoui64(sizeTok.c_str(), nullptr, 10);
        out.mtime = Net477FileTimeFromCivil(y, mo, d, hh, mm, 0, false);
        out.statLoaded = true;
        return !out.name.empty();
    }
    // Unix format.
    size_t pos = 0;
    std::wstring perm, links, owner, group, sizeTok, mon, day, yearOrTime;
    if (!Ftp477NextField(line, pos, perm) || perm.size() < 10) return false;
    wchar_t kind = perm[0];
    if (kind != L'-' && kind != L'd' && kind != L'l' && kind != L'b' &&
        kind != L'c' && kind != L'p' && kind != L's')
        return false;
    if (!Ftp477NextField(line, pos, links) || !Ftp477NextField(line, pos, owner) ||
        !Ftp477NextField(line, pos, group) || !Ftp477NextField(line, pos, sizeTok) ||
        !Ftp477NextField(line, pos, mon) || !Ftp477NextField(line, pos, day) ||
        !Ftp477NextField(line, pos, yearOrTime))
        return false;
    int month = Ftp477MonthFromName(mon);
    if (!month) return false;
    while (pos < line.size() && (line[pos] == L' ' || line[pos] == L'\t')) ++pos;
    if (pos >= line.size()) return false;
    std::wstring name = line.substr(pos);
    out.isDir = kind == L'd';
    out.isLink = kind == L'l';
    if (out.isLink) {
        size_t arrow = name.find(L" -> ");
        if (arrow != std::wstring::npos) name = name.substr(0, arrow);
        out.isDir = false;   // never recurse through a symlink (loop risk)
    }
    out.name = name;
    out.size = _wcstoui64(sizeTok.c_str(), nullptr, 10);
    int d = _wtoi(day.c_str());
    size_t colon = yearOrTime.find(L':');
    if (colon != std::wstring::npos) {
        int hh = _wtoi(yearOrTime.substr(0, colon).c_str());
        int mm = _wtoi(yearOrTime.substr(colon + 1).c_str());
        SYSTEMTIME now = {};
        GetLocalTime(&now);
        ULONGLONG ft = Net477FileTimeFromCivil(now.wYear, month, d, hh, mm, 0, false);
        FILETIME nowFt = {};
        SystemTimeToFileTime(&now, &nowFt);   // local-as-UTC only for the delta test
        ULONGLONG nowLocal = ((ULONGLONG)nowFt.dwHighDateTime << 32) | nowFt.dwLowDateTime;
        // Compare in local terms: rebuild ft without tz shift for the test.
        SYSTEMTIME st = {};
        st.wYear = now.wYear; st.wMonth = (WORD)month; st.wDay = (WORD)d;
        st.wHour = (WORD)hh; st.wMinute = (WORD)mm;
        FILETIME raw = {};
        SystemTimeToFileTime(&st, &raw);
        ULONGLONG raw64 = ((ULONGLONG)raw.dwHighDateTime << 32) | raw.dwLowDateTime;
        if (raw64 > nowLocal + 864000000000ULL)   // >1 day in the future
            ft = Net477FileTimeFromCivil(now.wYear - 1, month, d, hh, mm, 0, false);
        out.mtime = ft;
    } else {
        int y = _wtoi(yearOrTime.c_str());
        if (y > 0) out.mtime = Net477FileTimeFromCivil(y, month, d, 0, 0, 0, false);
    }
    out.statLoaded = true;
    return !out.name.empty();
}
// One MLSD line: "type=file;size=1234;modify=20240102150405; name with spaces"
// Facts are case-insensitive; the name is everything after the first "; "
// (the space after the last fact). type=cdir/pdir yield name "." / ".." as
// reported so the caller can skip them uniformly.
static bool Ftp477ParseMlsdLine(const std::wstring& lineIn, Ftp477Entry& out) {
    out = Ftp477Entry();
    std::wstring line = lineIn;
    while (!line.empty() && (line.back() == L'\r' || line.back() == L'\n')) line.pop_back();
    size_t sp = line.find(L"; ");
    std::wstring facts, name;
    if (sp == std::wstring::npos) {
        // No facts at all (some servers emit bare names): accept as a file.
        name = Trim(line);
        if (name.empty()) return false;
        out.name = name;
        return true;
    }
    facts = line.substr(0, sp + 1);
    name = line.substr(sp + 2);
    if (name.empty()) return false;
    out.name = name;
    size_t pos = 0;
    while (pos < facts.size()) {
        size_t semi = facts.find(L';', pos);
        std::wstring fact = facts.substr(pos, semi == std::wstring::npos
                                                  ? std::wstring::npos : semi - pos);
        pos = semi == std::wstring::npos ? facts.size() : semi + 1;
        size_t eq = fact.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = Lower(Trim(fact.substr(0, eq)));
        std::wstring val = fact.substr(eq + 1);
        if (key == L"type") {
            std::wstring v = Lower(val);
            out.isDir = v == L"dir" || v == L"cdir" || v == L"pdir";
            out.isLink = v.find(L"link") != std::wstring::npos ||
                         v.find(L"symlink") != std::wstring::npos;
            if (out.isLink) out.isDir = false;
        } else if (key == L"size") {
            out.size = _wcstoui64(val.c_str(), nullptr, 10);
            out.statLoaded = true;
        } else if (key == L"modify" && val.size() >= 14) {
            auto num = [&](size_t at, size_t n) { return _wtoi(val.substr(at, n).c_str()); };
            out.mtime = Net477FileTimeFromCivil(num(0, 4), num(4, 2), num(6, 2),
                                                num(8, 2), num(10, 2), num(12, 2), true);
            out.statLoaded = true;
        }
    }
    if (out.isDir) out.statLoaded = true;
    return true;
}

// ---- FTP client -------------------------------------------------------------
struct Ftp477Client {
    Ftp477Config cfg;
    Net477Sock ctrl;
    std::string ctrlBuf;
    volatile LONG* cancel = nullptr;
    bool mlsdBroken = false;      // server refused MLSD once: use LIST after
    std::wstring lastError;

    bool ReadLine(std::string& line) {
        for (;;) {
            size_t nl = ctrlBuf.find('\n');
            if (nl != std::string::npos) {
                line = ctrlBuf.substr(0, nl);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                ctrlBuf.erase(0, nl + 1);
                return true;
            }
            if (Net477Cancelled(cancel)) return false;
            char tmp[8192];
            int n = ctrl.RecvSome(tmp, sizeof(tmp));
            if (n <= 0) return false;
            ctrlBuf.append(tmp, (size_t)n);
            if (ctrlBuf.size() > 1024 * 1024) return false;   // runaway reply
        }
    }
    // Full (possibly multi-line) reply: "230-..." lines until "230 ...".
    bool ReadReply(int& code, std::string& text) {
        text.clear();
        std::string line;
        if (!ReadLine(line)) { code = 0; return false; }
        if (line.size() < 3 || !isdigit((BYTE)line[0])) { code = 0; text = line; return false; }
        code = atoi(line.substr(0, 3).c_str());
        text = line;
        if (line.size() > 3 && line[3] == '-') {
            std::string prefix = line.substr(0, 3) + " ";
            for (int guard = 0; guard < 1000; ++guard) {
                if (!ReadLine(line)) return false;
                text += "\n" + line;
                if (line.rfind(prefix, 0) == 0 || line == line.substr(0, 3)) break;
            }
        }
        return true;
    }
    bool Cmd(const std::string& c, int& code, std::string& text) {
        if (!ctrl.SendAll(c + "\r\n")) { code = 0; return false; }
        return ReadReply(code, text);
    }
    // Command whose argument must never appear in status/logs (PASS).
    bool CmdSecret(const std::string& c, int& code) {
        std::string text;
        return Cmd(c, code, text);
    }
    bool Expect(const std::string& c, int want1, int want2 = -1) {
        int code = 0; std::string text;
        if (!Cmd(c, code, text)) { lastError = L"FTP connection lost"; return false; }
        if (code == want1 || code == want2) return true;
        lastError = L"FTP server replied " + std::to_wstring(code) + L" to " +
                    Net477DecodeRemote(c.substr(0, c.find(' ')));
        return false;
    }

    bool Connect(std::wstring& status) {
        if (!ctrl.Connect(cfg.host, cfg.port, cfg.timeoutMs, status)) return false;
        if (cfg.implicitTls) {
            if (!ctrl.StartTls(cfg.host, status)) {
                status = L"Implicit FTPS: " + status;
                return false;
            }
        }
        int code = 0; std::string text;
        if (!ReadReply(code, text) || code != 220) {
            status = L"FTP greeting failed (code " + std::to_wstring(code) + L")";
            return false;
        }
        if (cfg.useTls && !cfg.implicitTls) {
            if (!Expect("AUTH TLS", 234)) {
                status = L"FTPS AUTH TLS refused: " + lastError;
                return false;
            }
            if (!ctrl.StartTls(cfg.host, status)) {
                status = L"FTPS: " + status;
                return false;
            }
            if (!Expect("PBSZ 0", 200) || !Expect("PROT P", 200)) {
                status = L"FTPS PBSZ/PROT refused: " + lastError;
                return false;
            }
        }
        std::wstring user = cfg.user.empty() ? L"anonymous" : cfg.user;
        std::wstring pass = cfg.pass;
        if (cfg.user.empty() && pass.empty()) pass = L"anonymous@";
        if (!Cmd("USER " + StToUtf8(user), code, text)) {
            status = L"FTP connection lost at USER";
            return false;
        }
        if (code == 331) {
            if (!CmdSecret("PASS " + StToUtf8(pass), code)) {
                status = L"FTP connection lost at PASS";
                return false;
            }
        }
        if (code != 230) {
            status = L"FTP login failed (code " + std::to_wstring(code) + L")";
            return false;
        }
        Expect("TYPE I", 200);
        // Best-effort UTF-8 names; ignore refusal (names decoded heuristically).
        int c2 = 0; std::string t2;
        Cmd("OPTS UTF8 ON", c2, t2);
        return true;
    }
    void Quit() {
        int code = 0; std::string text;
        if (ctrl.Connected()) Cmd("QUIT", code, text);
        ctrl.Close();
    }

    // Open a passive data connection (EPSV first, PASV fallback). With FTPS
    // the data channel gets its own TLS handshake (PROT P); session reuse is
    // not attempted (see header note).
    bool OpenData(Net477Sock& data, std::wstring& status) {
        int code = 0; std::string text;
        std::wstring host = cfg.host;
        int port = 0;
        bool ok = false;
        if (Cmd("EPSV", code, text) && code == 229 && Ftp477ParseEpsv(text, port)) {
            ok = true;
        } else if (Cmd("PASV", code, text) && code == 227) {
            std::string h;
            if (Ftp477ParsePasv(text, h, port)) {
                // Trust the PASV address only if it is not a private address
                // handed out by a NAT'd server while we connected publicly:
                // classic fix is to reuse the control host in that case.
                bool pasvPrivate = Net477IsPrivateIp(h);
                bool ctrlPrivate = Net477IsPrivateIp(StToUtf8(cfg.host));
                host = (pasvPrivate && !ctrlPrivate) ? cfg.host : Net477DecodeRemote(h);
                ok = true;
            }
        }
        if (!ok) {
            status = L"FTP passive mode refused (code " + std::to_wstring(code) + L")";
            return false;
        }
        if (!data.Connect(host, port, cfg.timeoutMs, status)) return false;
        if (ctrl.tls) {
            if (!data.StartTls(cfg.host, status)) {
                status = L"FTPS data channel: " + status;
                data.Close();
                return false;
            }
        }
        return true;
    }
    // Read a whole data stream (listing) with a byte cap.
    bool ReadDataAll(Net477Sock& data, std::string& out, size_t cap) {
        out.clear();
        char tmp[32768];
        for (;;) {
            if (Net477Cancelled(cancel)) return false;
            int n = data.RecvSome(tmp, sizeof(tmp));
            if (n < 0) return false;
            if (n == 0) return true;
            out.append(tmp, (size_t)n);
            if (out.size() > cap) return false;
        }
    }
    // List one directory. MLSD first (unless known broken), LIST fallback.
    bool ListDir(const std::wstring& path, std::vector<Ftp477Entry>& entries,
                 std::wstring& status) {
        entries.clear();
        for (int attempt = 0; attempt < 2; ++attempt) {
            bool useMlsd = !mlsdBroken && attempt == 0;
            Net477Sock data;
            if (!OpenData(data, status)) return false;
            int code = 0; std::string text;
            std::string cmd = (useMlsd ? "MLSD " : "LIST ") + StToUtf8(path);
            if (!Cmd(cmd, code, text)) { status = L"FTP connection lost"; return false; }
            if (code >= 400) {
                data.Close();
                if (useMlsd) { mlsdBroken = true; continue; }
                status = L"FTP cannot list " + path + L" (code " +
                         std::to_wstring(code) + L")";
                return false;
            }
            std::string raw;
            bool readOk = ReadDataAll(data, raw, 64u * 1024 * 1024);
            data.Close();
            int doneCode = 0; std::string doneText;
            ReadReply(doneCode, doneText);   // 226 / 250 (best effort)
            if (!readOk) { status = L"FTP listing transfer failed for " + path; return false; }
            size_t pos = 0;
            while (pos <= raw.size()) {
                size_t nl = raw.find('\n', pos);
                std::string lineA = raw.substr(pos, nl == std::string::npos
                                                        ? std::string::npos : nl - pos);
                pos = nl == std::string::npos ? raw.size() + 1 : nl + 1;
                if (!lineA.empty() && lineA.back() == '\r') lineA.pop_back();
                if (lineA.empty()) continue;
                Ftp477Entry e;
                std::wstring lineW = Net477DecodeRemote(lineA);
                bool parsed = useMlsd ? Ftp477ParseMlsdLine(lineW, e)
                                      : Ftp477ParseListLine(lineW, e);
                if (parsed && e.name != L"." && e.name != L"..")
                    entries.push_back(e);
            }
            return true;
        }
        status = L"FTP listing failed for " + path;
        return false;
    }
    // RETR one file into the grep sink, capped. Returns true if the transfer
    // ran (hit or not); sink.Found()/Line()/Snippet() carry the result.
    bool RetrGrep(const std::wstring& path, GrepSink& sink, ULONGLONG cap,
                  std::wstring& status) {
        Net477Sock data;
        if (!OpenData(data, status)) return false;
        int code = 0; std::string text;
        if (!Cmd("RETR " + StToUtf8(path), code, text)) {
            status = L"FTP connection lost";
            return false;
        }
        if (code >= 400) {
            data.Close();
            status = L"FTP cannot read " + path + L" (code " + std::to_wstring(code) + L")";
            return false;
        }
        ULONGLONG seen = 0;
        char tmp[65536];
        bool aborted = false;
        for (;;) {
            if (Net477Cancelled(cancel)) { aborted = true; break; }
            int n = data.RecvSome(tmp, sizeof(tmp));
            if (n < 0) { aborted = true; break; }
            if (n == 0) break;
            seen += (ULONGLONG)n;
            if (!sink.Write((const BYTE*)tmp, (size_t)n)) { aborted = true; break; }
            if (seen >= cap) { aborted = true; break; }
        }
        data.Close();   // early close signals abort to the server
        int doneCode = 0; std::string doneText;
        ReadReply(doneCode, doneText);   // 226, or 426 after an abort
        (void)aborted;
        sink.Finish();
        return true;
    }
};

static std::wstring Ftp477JoinPath(const std::wstring& dir, const std::wstring& name) {
    if (dir.empty() || dir == L"/") return L"/" + name;
    std::wstring d = dir;
    while (!d.empty() && d.back() == L'/') d.pop_back();
    return d + L"/" + name;
}
static std::wstring Ftp477UrlBase(const Ftp477Config& cfg) {
    std::wstring scheme = (cfg.useTls || cfg.implicitTls) ? L"ftps://" : L"ftp://";
    std::wstring base = scheme + cfg.host;
    int defPort = cfg.implicitTls ? 990 : 21;
    if (cfg.port != defPort) base += L":" + std::to_wstring(cfg.port);
    return base;
}

// Recursive FTP/FTPS search. Semantics:
//   contentQuery empty  -> rows whose name matches nameQuery (boolean query,
//                          empty = everything, dirs included).
//   contentQuery set    -> text-like files (size <= maxContentBytes when the
//                          size is known) whose content greps positive AND
//                          whose name matches nameQuery (if given); dirs are
//                          walked but not returned. Requires contentSearch
//                          (implied true when contentQuery is non-empty).
// Returns true if the walk completed (even with zero hits); false on
// connect/login/root-list failure or cancel. status always describes the
// outcome (counts, caps hit, first error) and never contains the password.
static bool Ftp477Search(const Ftp477Config& cfgIn, const std::wstring& nameQuery,
                         const std::wstring& contentQuery,
                         std::vector<UltraRow>& out, std::wstring& status,
                         volatile LONG* cancelFlag = nullptr) {
    Ftp477Config cfg = cfgIn;
    if (cfg.port <= 0) cfg.port = cfg.implicitTls ? 990 : 21;
    if (cfg.root.empty()) cfg.root = L"/";
    if (cfg.maxEntries <= 0) cfg.maxEntries = 20000;
    if (cfg.maxResults <= 0) cfg.maxResults = 5000;
    bool wantContent = cfg.contentSearch && !Trim(contentQuery).empty();
    if (!Trim(contentQuery).empty()) wantContent = true;
    Net477NameMatcher matcher;
    matcher.Init(nameQuery);
    Ftp477Client client;
    client.cfg = cfg;
    client.cancel = cancelFlag;
    if (!client.Connect(status)) return false;
    std::wstring base = Ftp477UrlBase(cfg);
    std::wstring where = (cfg.useTls || cfg.implicitTls) ? L"FTPS" : L"FTP";
    struct DirItem { std::wstring path; int depth; };
    std::vector<DirItem> stack;
    stack.push_back({ cfg.root, 0 });
    std::set<std::wstring> visited;
    long long visitedEntries = 0;
    int dirsWalked = 0, filesGrepped = 0, listErrors = 0;
    bool capped = false, cancelled = false, rootFailed = false;
    std::wstring firstError;
    while (!stack.empty()) {
        if (Net477Cancelled(cancelFlag)) { cancelled = true; break; }
        if ((int)out.size() >= cfg.maxResults) { capped = true; break; }
        DirItem cur = stack.back();
        stack.pop_back();
        std::wstring key = Lower(cur.path);
        if (visited.count(key)) continue;
        visited.insert(key);
        std::vector<Ftp477Entry> entries;
        std::wstring listStatus;
        if (!client.ListDir(cur.path, entries, listStatus)) {
            if (dirsWalked == 0 && visitedEntries == 0) {
                status = listStatus;
                rootFailed = true;
                break;
            }
            ++listErrors;
            if (firstError.empty()) firstError = listStatus;
            continue;
        }
        ++dirsWalked;
        for (const Ftp477Entry& e : entries) {
            if (Net477Cancelled(cancelFlag)) { cancelled = true; break; }
            if (++visitedEntries > cfg.maxEntries) { capped = true; break; }
            if ((int)out.size() >= cfg.maxResults) { capped = true; break; }
            std::wstring full = Ftp477JoinPath(cur.path, e.name);
            if (e.isDir && cur.depth < cfg.maxDepth)
                stack.push_back({ full, cur.depth + 1 });
            bool nameOk = matcher.Match(e.name);
            if (!wantContent) {
                if (!nameOk) continue;
                UltraRow row;
                row.name = e.name;
                row.dir = base + cur.path;
                row.fullPath = base + full;
                row.ext = e.isDir ? L"" : Net477ExtOf(e.name);
                row.size = e.size;
                row.mtime = e.mtime;
                row.attrs = e.isDir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
                row.isDir = e.isDir;
                row.statLoaded = e.statLoaded;
                row.matchWhere = where;
                out.push_back(row);
            } else {
                if (e.isDir || !nameOk) continue;
                if (!Net477TextLike(e.name)) continue;
                if (e.statLoaded && e.size > cfg.maxContentBytes) continue;
                GrepSink sink(contentQuery, cfg.grepOpts, false);
                std::wstring retrStatus;
                ++filesGrepped;
                if (!client.RetrGrep(full, sink, cfg.maxContentBytes, retrStatus)) {
                    ++listErrors;
                    if (firstError.empty()) firstError = retrStatus;
                    continue;
                }
                if (!sink.Found()) continue;
                UltraRow row;
                row.name = e.name;
                row.dir = base + cur.path;
                row.fullPath = base + full;
                row.ext = Net477ExtOf(e.name);
                row.size = e.size;
                row.mtime = e.mtime;
                row.attrs = FILE_ATTRIBUTE_NORMAL;
                row.isDir = false;
                row.statLoaded = e.statLoaded;
                row.matchLine = sink.Line();
                row.snippet = sink.Snippet();
                row.matchWhere = where + L" content";
                out.push_back(row);
            }
        }
    }
    client.Quit();
    if (rootFailed) return false;
    status = where + L" " + cfg.host + L": " + std::to_wstring(out.size()) +
             L" result(s), " + std::to_wstring(visitedEntries) + L" entries in " +
             std::to_wstring(dirsWalked) + L" folder(s)";
    if (wantContent) status += L", " + std::to_wstring(filesGrepped) + L" file(s) grepped";
    if (capped) status += L" (cap reached)";
    if (cancelled) status += L" (cancelled)";
    if (listErrors) status += L", " + std::to_wstring(listErrors) + L" error(s): " + firstError;
    return !cancelled;
}

// ============================================================================
// 2. WebDAV / SharePoint search (Partial: no OAuth2 / Microsoft Graph)
// ============================================================================
struct Dav477Config {
    std::wstring url;             // e.g. https://host/sites/team/Shared%20Documents
    std::wstring user;            // Basic/Digest/NTLM via WinInet challenge
    std::wstring pass;            // never logged / never put in status
    std::wstring bearer;          // optional OAuth access token (parent-obtained)
    bool preemptiveBasic = false; // send Authorization: Basic without waiting for 401
    bool contentSearch = false;
    ULONGLONG maxContentBytes = 8ULL * 1024 * 1024;
    int maxEntries = 20000;
    int maxDepth = 12;
    int maxResults = 5000;
    int timeoutMs = 30000;
    UltraGrepOpts grepOpts;
};
struct Dav477Entry {
    std::wstring hrefPath;        // decoded absolute path on the server
    std::wstring name;
    bool isDir = false;
    ULONGLONG size = 0;
    ULONGLONG mtime = 0;
    bool statLoaded = false;
};

static std::string Net477Base64(const std::string& in) {
    static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    size_t i = 0;
    while (i + 3 <= in.size()) {
        unsigned v = ((BYTE)in[i] << 16) | ((BYTE)in[i + 1] << 8) | (BYTE)in[i + 2];
        out += T[(v >> 18) & 63]; out += T[(v >> 12) & 63];
        out += T[(v >> 6) & 63];  out += T[v & 63];
        i += 3;
    }
    size_t rem = in.size() - i;
    if (rem == 1) {
        unsigned v = (BYTE)in[i] << 16;
        out += T[(v >> 18) & 63]; out += T[(v >> 12) & 63]; out += "==";
    } else if (rem == 2) {
        unsigned v = ((BYTE)in[i] << 16) | ((BYTE)in[i + 1] << 8);
        out += T[(v >> 18) & 63]; out += T[(v >> 12) & 63]; out += T[(v >> 6) & 63]; out += "=";
    }
    return out;
}
// Split http(s)://[user@]host[:port][/path] (IPv6 literals supported).
static bool Dav477ParseUrl(const std::wstring& url, bool& https, std::wstring& host,
                           int& port, std::wstring& path) {
    https = false; host.clear(); path = L"/"; port = 0;
    std::wstring u = Trim(url);
    size_t schemeEnd = u.find(L"://");
    if (schemeEnd == std::wstring::npos) return false;
    std::wstring scheme = Lower(u.substr(0, schemeEnd));
    if (scheme == L"https") https = true;
    else if (scheme != L"http") return false;
    std::wstring rest = u.substr(schemeEnd + 3);
    size_t slash = rest.find(L'/');
    std::wstring authority = slash == std::wstring::npos ? rest : rest.substr(0, slash);
    if (slash != std::wstring::npos) path = rest.substr(slash);
    size_t at = authority.rfind(L'@');
    if (at != std::wstring::npos) authority = authority.substr(at + 1);
    if (authority.empty()) return false;
    if (authority[0] == L'[') {                       // [::1]:8080
        size_t close = authority.find(L']');
        if (close == std::wstring::npos) return false;
        host = authority.substr(1, close - 1);
        if (close + 1 < authority.size() && authority[close + 1] == L':')
            port = _wtoi(authority.substr(close + 2).c_str());
    } else {
        size_t colon = authority.rfind(L':');
        if (colon != std::wstring::npos) {
            host = authority.substr(0, colon);
            port = _wtoi(authority.substr(colon + 1).c_str());
        } else host = authority;
    }
    if (port <= 0) port = https ? 443 : 80;
    if (path.empty()) path = L"/";
    // Strip query/fragment from the collection path.
    size_t q = path.find_first_of(L"?#");
    if (q != std::wstring::npos) path = path.substr(0, q);
    if (path.empty()) path = L"/";
    return !host.empty();
}
// Percent-encode a decoded server path for the request line (keeps '/').
static std::string Dav477EncodePath(const std::wstring& decodedPath) {
    std::string utf8 = StToUtf8(decodedPath);
    std::string out;
    size_t pos = 0;
    while (pos <= utf8.size()) {
        size_t slash = utf8.find('/', pos);
        std::string seg = utf8.substr(pos, slash == std::string::npos
                                               ? std::string::npos : slash - pos);
        if (!out.empty() || pos > 0) out += "/";
        out += UrlEncode(seg);
        if (slash == std::string::npos) break;
        pos = slash + 1;
    }
    if (out.empty()) out = "/";
    return out;
}
static std::wstring Dav477DecodeHref(const std::string& href) {
    std::string h = Net477TrimA(href);
    size_t scheme = h.find("://");
    if (scheme != std::string::npos) {
        size_t slash = h.find('/', scheme + 3);
        h = slash == std::string::npos ? "/" : h.substr(slash);
    }
    size_t q = h.find_first_of("?#");
    if (q != std::string::npos) h = h.substr(0, q);
    // Percent-decode only: '+' is a literal plus in a path (UrlDecode would
    // turn it into a space -- that is query-string semantics).
    std::string dec;
    for (size_t i = 0; i < h.size(); ++i) {
        if (h[i] == '%' && i + 2 < h.size() && isxdigit((BYTE)h[i + 1]) &&
            isxdigit((BYTE)h[i + 2])) {
            auto hv = [](char c) {
                return c <= '9' ? c - '0' : (c <= 'F' ? c - 'A' + 10 : c - 'a' + 10);
            };
            dec += (char)(hv(h[i + 1]) * 16 + hv(h[i + 2]));
            i += 2;
        } else dec += h[i];
    }
    return Net477DecodeRemote(dec);
}
static std::wstring Dav477XmlUnescape(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '&') {
            size_t semi = s.find(';', i);
            if (semi != std::string::npos && semi - i <= 10) {
                std::string ent = s.substr(i + 1, semi - i - 1);
                if (ent == "amp") out += '&';
                else if (ent == "lt") out += '<';
                else if (ent == "gt") out += '>';
                else if (ent == "quot") out += '"';
                else if (ent == "apos") out += '\'';
                else if (ent.size() > 1 && ent[0] == '#') {
                    int v = (ent[1] == 'x' || ent[1] == 'X')
                                ? (int)strtol(ent.c_str() + 2, nullptr, 16)
                                : atoi(ent.c_str() + 1);
                    if (v > 0 && v < 0x110000) out += StToUtf8(std::wstring(1, (wchar_t)v));
                } else out += s.substr(i, semi - i + 1);
                i = semi + 1;
                continue;
            }
        }
        out += s[i++];
    }
    return Net477DecodeRemote(out);
}
// "Mon, 02 Jan 2024 15:04:05 GMT" (RFC 1123) or ISO-8601 fallback.
static ULONGLONG Dav477ParseHttpDate(const std::wstring& sIn) {
    std::wstring s = Trim(sIn);
    // ISO: 2024-01-02T15:04:05Z
    int y = 0, mo = 0, d = 0, hh = 0, mm = 0, ss = 0;
    if (s.size() >= 19 && iswdigit(s[0]) && s[4] == L'-') {
        if (swscanf_s(s.c_str(), L"%d-%d-%dT%d:%d:%d", &y, &mo, &d, &hh, &mm, &ss) >= 3)
            return Net477FileTimeFromCivil(y, mo, d, hh, mm, ss, true);
        return 0;
    }
    size_t pos = 0;
    std::wstring tok;
    // Skip weekday token(s) until the day number.
    std::vector<std::wstring> toks;
    while (Ftp477NextField(s, pos, tok)) toks.push_back(tok);
    for (size_t i = 0; i + 3 < toks.size(); ++i) {
        int month = Ftp477MonthFromName(toks[i + 1]);
        if (!month) continue;
        d = _wtoi(toks[i].c_str());
        y = _wtoi(toks[i + 2].c_str());
        if (d < 1 || y < 1601) continue;
        if (i + 3 < toks.size())
            swscanf_s(toks[i + 3].c_str(), L"%d:%d:%d", &hh, &mm, &ss);
        return Net477FileTimeFromCivil(y, month, d, hh, mm, ss, true);
    }
    return 0;
}
// Parse a PROPFIND 207 multistatus body. Namespace-prefix agnostic: tags are
// matched by local name. Pure function (self-tested with a fixture).
static bool Dav477ParsePropfind(const std::string& xml, std::vector<Dav477Entry>& out) {
    out.clear();
    Dav477Entry cur;
    bool inResponse = false, haveHref = false;
    std::string curTag;           // local name of the open leaf tag
    size_t i = 0;
    while (i < xml.size()) {
        size_t lt = xml.find('<', i);
        if (lt == std::string::npos) break;
        if (inResponse && !curTag.empty() && lt > i) {
            std::string text = xml.substr(i, lt - i);
            if (curTag == "href") {
                cur.hrefPath = Dav477DecodeHref(Net477TrimA(text));
                haveHref = !cur.hrefPath.empty();
            } else if (curTag == "displayname") {
                cur.name = Dav477XmlUnescape(Net477TrimA(text));
            } else if (curTag == "getcontentlength") {
                cur.size = _strtoui64(Net477TrimA(text).c_str(), nullptr, 10);
                cur.statLoaded = true;
            } else if (curTag == "getlastmodified") {
                cur.mtime = Dav477ParseHttpDate(Dav477XmlUnescape(Net477TrimA(text)));
                if (cur.mtime) cur.statLoaded = true;
            }
            curTag.clear();
        }
        size_t gt = xml.find('>', lt);
        if (gt == std::string::npos) break;
        std::string tag = xml.substr(lt + 1, gt - lt - 1);
        i = gt + 1;
        if (tag.empty() || tag[0] == '?' || tag[0] == '!') continue;
        bool closing = tag[0] == '/';
        bool selfClose = !tag.empty() && tag.back() == '/';
        std::string name = closing ? tag.substr(1) : tag;
        size_t sp = name.find_first_of(" \t\r\n/");
        if (sp != std::string::npos) name = name.substr(0, sp);
        size_t colon = name.rfind(':');
        std::string local = Net477LowerA(colon == std::string::npos
                                             ? name : name.substr(colon + 1));
        if (local == "response") {
            if (!closing) {
                cur = Dav477Entry();
                inResponse = true;
                haveHref = false;
            } else if (inResponse) {
                if (haveHref) {
                    if (cur.name.empty()) cur.name = Net477BaseName(cur.hrefPath);
                    if (!cur.isDir && !cur.hrefPath.empty() && cur.hrefPath.back() == L'/')
                        cur.isDir = true;
                    if (cur.isDir) cur.statLoaded = true;
                    out.push_back(cur);
                }
                inResponse = false;
            }
            curTag.clear();
            continue;
        }
        if (!inResponse) continue;
        if (local == "collection" && !closing) cur.isDir = true;
        if (!closing && !selfClose &&
            (local == "href" || local == "displayname" ||
             local == "getcontentlength" || local == "getlastmodified"))
            curTag = local;
        else if (closing && local == curTag)
            curTag.clear();
    }
    return !out.empty();
}

// ---- WinInet transport -------------------------------------------------------
struct Dav477Client {
    Dav477Config cfg;
    HINTERNET session = nullptr, conn = nullptr;
    bool https = false;
    std::wstring host;
    int port = 443;
    volatile LONG* cancel = nullptr;

    ~Dav477Client() { Close(); }
    void Close() {
        if (conn) { InternetCloseHandle(conn); conn = nullptr; }
        if (session) { InternetCloseHandle(session); session = nullptr; }
    }
    bool Open(std::wstring& rootPath, std::wstring& status) {
        if (!Dav477ParseUrl(cfg.url, https, host, port, rootPath)) {
            status = L"WebDAV URL must start with http:// or https://";
            return false;
        }
        rootPath = Dav477DecodeHref(StToUtf8(rootPath));   // store decoded
        session = InternetOpenW(L"StarDesktop/4.77", INTERNET_OPEN_TYPE_PRECONFIG,
                                nullptr, nullptr, 0);
        if (!session) { status = L"WinInet unavailable"; return false; }
        DWORD to = (DWORD)(cfg.timeoutMs > 0 ? cfg.timeoutMs : 30000);
        InternetSetOptionW(session, INTERNET_OPTION_CONNECT_TIMEOUT, &to, sizeof(to));
        InternetSetOptionW(session, INTERNET_OPTION_RECEIVE_TIMEOUT, &to, sizeof(to));
        InternetSetOptionW(session, INTERNET_OPTION_SEND_TIMEOUT, &to, sizeof(to));
        conn = InternetConnectW(session, host.c_str(), (INTERNET_PORT)port,
                                cfg.user.empty() ? nullptr : cfg.user.c_str(),
                                cfg.pass.empty() ? nullptr : cfg.pass.c_str(),
                                INTERNET_SERVICE_HTTP, 0, 0);
        if (!conn) { status = L"WebDAV connect failed for " + host; return false; }
        return true;
    }
    std::wstring AuthHeaders() const {
        std::wstring h;
        if (!cfg.bearer.empty())
            h += L"Authorization: Bearer " + cfg.bearer + L"\r\n";
        else if (cfg.preemptiveBasic && !cfg.user.empty()) {
            std::string cred = StToUtf8(cfg.user) + ":" + StToUtf8(cfg.pass);
            h += L"Authorization: Basic " + Net477DecodeRemote(Net477Base64(cred)) + L"\r\n";
        }
        return h;
    }
    // One request. bodyOut capped; grepSink (optional) receives the body
    // streamed instead of bodyOut. Follows up to 3 same-host redirects
    // manually (WinInet does not reliably redirect PROPFIND).
    bool Request(const wchar_t* method, const std::wstring& decodedPath,
                 const std::wstring& extraHeaders, const std::string& body,
                 int& statusCode, std::string& bodyOut, size_t bodyCap,
                 GrepSink* grepSink, ULONGLONG grepCap, std::wstring& status) {
        std::wstring path = decodedPath;
        for (int hop = 0; hop < 4; ++hop) {
            if (Net477Cancelled(cancel)) { status = L"cancelled"; return false; }
            DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE |
                          INTERNET_FLAG_KEEP_CONNECTION;
            if (https) flags |= INTERNET_FLAG_SECURE;
            std::wstring reqPath = Net477DecodeRemote(Dav477EncodePath(path));
            HINTERNET req = HttpOpenRequestW(conn, method, reqPath.c_str(), nullptr,
                                             nullptr, nullptr, flags, 0);
            if (!req) { status = L"WebDAV request setup failed"; return false; }
            DWORD to = (DWORD)(cfg.timeoutMs > 0 ? cfg.timeoutMs : 30000);
            InternetSetOptionW(req, INTERNET_OPTION_RECEIVE_TIMEOUT, &to, sizeof(to));
            InternetSetOptionW(req, INTERNET_OPTION_SEND_TIMEOUT, &to, sizeof(to));
            std::wstring headers = AuthHeaders() + extraHeaders;
            BOOL sent = HttpSendRequestW(req, headers.empty() ? nullptr : headers.c_str(),
                                         (DWORD)headers.size(),
                                         body.empty() ? nullptr : (LPVOID)body.data(),
                                         (DWORD)body.size());
            if (!sent) {
                DWORD err = GetLastError();
                InternetCloseHandle(req);
                status = L"WebDAV " + std::wstring(method) + L" failed (WinInet error " +
                         std::to_wstring(err) + L")";
                return false;
            }
            DWORD code = 0, codeLen = sizeof(code);
            HttpQueryInfoW(req, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER,
                           &code, &codeLen, nullptr);
            statusCode = (int)code;
            if (code == 301 || code == 302 || code == 307 || code == 308) {
                wchar_t loc[2048] = {};
                DWORD locLen = sizeof(loc);
                bool haveLoc = HttpQueryInfoW(req, HTTP_QUERY_LOCATION, loc, &locLen,
                                              nullptr) != FALSE;
                InternetCloseHandle(req);
                if (!haveLoc || hop == 3) {
                    status = L"WebDAV redirect not followed (code " +
                             std::to_wstring(code) + L")";
                    return false;
                }
                bool rHttps; std::wstring rHost, rPath; int rPort;
                std::wstring locW = loc;
                if (locW.find(L"://") != std::wstring::npos) {
                    if (!Dav477ParseUrl(locW, rHttps, rHost, rPort, rPath) ||
                        Lower(rHost) != Lower(host)) {
                        status = L"WebDAV cross-host redirect refused";
                        return false;
                    }
                    path = Dav477DecodeHref(StToUtf8(rPath));
                } else {
                    path = Dav477DecodeHref(StToUtf8(locW));
                }
                continue;
            }
            bodyOut.clear();
            ULONGLONG seen = 0;
            bool readOk = true;
            std::vector<char> buf(65536);
            for (;;) {
                if (Net477Cancelled(cancel)) { readOk = false; break; }
                DWORD rd = 0;
                if (!InternetReadFile(req, buf.data(), (DWORD)buf.size(), &rd)) {
                    readOk = false;
                    break;
                }
                if (rd == 0) break;
                seen += rd;
                if (grepSink) {
                    if (!grepSink->Write((const BYTE*)buf.data(), rd)) break;
                    if (seen >= grepCap) break;
                } else {
                    bodyOut.append(buf.data(), rd);
                    if (bodyOut.size() > bodyCap) { readOk = false; break; }
                }
            }
            InternetCloseHandle(req);
            if (grepSink) grepSink->Finish();
            if (!readOk && !grepSink) {
                status = L"WebDAV response read failed for " + path;
                return false;
            }
            return true;
        }
        status = L"WebDAV too many redirects";
        return false;
    }
    bool Propfind(const std::wstring& decodedPath, std::vector<Dav477Entry>& entries,
                  std::wstring& status) {
        static const char* kBody =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<propfind xmlns=\"DAV:\"><prop>"
            "<displayname/><getcontentlength/><getlastmodified/>"
            "<resourcetype/><getcontenttype/>"
            "</prop></propfind>";
        int code = 0;
        std::string body;
        if (!Request(L"PROPFIND", decodedPath,
                     L"Depth: 1\r\nContent-Type: application/xml; charset=utf-8\r\n",
                     kBody, code, body, 32u * 1024 * 1024, nullptr, 0, status))
            return false;
        if (code == 401 || code == 403) {
            status = L"WebDAV authentication rejected (code " + std::to_wstring(code) +
                     L") -- check user/password or Bearer token";
            return false;
        }
        if (code != 207) {
            status = L"WebDAV PROPFIND " + decodedPath + L" returned code " +
                     std::to_wstring(code) + L" (207 expected; server may not speak WebDAV)";
            return false;
        }
        if (!Dav477ParsePropfind(body, entries)) {
            status = L"WebDAV PROPFIND response had no entries for " + decodedPath;
            return false;
        }
        return true;
    }
    // 4.78.0 DASL SEARCH (RFC 5323 basicsearch, deep scope, displayname
    // LIKE %term%). Returns the HTTP code via codeOut so the caller can
    // fall back to the PROPFIND walk on 400/405/501 (servers without DASL:
    // most plain WebDAV; SharePoint search service usually answers).
    // The 207 multistatus body parses with the PROPFIND parser.
    bool SearchDasl(const std::wstring& decodedPath, const std::wstring& nameTerm,
                    std::vector<Dav477Entry>& entries, int& codeOut,
                    std::wstring& status) {
        entries.clear();
        codeOut = 0;
        std::string body;
        if (!Request(L"SEARCH", decodedPath,
                     L"Content-Type: application/xml; charset=utf-8\r\n",
                     Dav478BuildDaslBody(decodedPath, nameTerm), codeOut, body,
                     32u * 1024 * 1024, nullptr, 0, status))
            return false;
        if (codeOut != 207) return false;
        Dav477ParsePropfind(body, entries);   // empty result set is valid
        return true;
    }
};

static std::wstring Dav477TrimSlash(std::wstring p) {
    while (p.size() > 1 && p.back() == L'/') p.pop_back();
    return p;
}
// Recursive WebDAV search; same name/content semantics as Ftp477Search.
static bool Dav477Search(const Dav477Config& cfgIn, const std::wstring& nameQuery,
                         const std::wstring& contentQuery,
                         std::vector<UltraRow>& out, std::wstring& status,
                         volatile LONG* cancelFlag = nullptr) {
    Dav477Config cfg = cfgIn;
    if (cfg.maxEntries <= 0) cfg.maxEntries = 20000;
    if (cfg.maxResults <= 0) cfg.maxResults = 5000;
    bool wantContent = !Trim(contentQuery).empty();
    Net477NameMatcher matcher;
    matcher.Init(nameQuery);
    Dav477Client client;
    client.cfg = cfg;
    client.cancel = cancelFlag;
    std::wstring rootPath;
    if (!client.Open(rootPath, status)) return false;
    std::wstring base = std::wstring(client.https ? L"https://" : L"http://") + client.host;
    int defPort = client.https ? 443 : 80;
    if (client.port != defPort) base += L":" + std::to_wstring(client.port);
    // 4.78.0: try DASL SEARCH first for a plain single-term name query
    // (server-side deep search); fall back to the PROPFIND walk when the
    // server does not speak DASL (400/405/501) or the request fails.
    {
        std::wstring term = Trim(nameQuery);
        bool plainTerm = !term.empty() &&
                         term.find_first_of(L" \t()\"*?") == std::wstring::npos &&
                         Lower(term) != L"and" && Lower(term) != L"or" &&
                         Lower(term) != L"not";
        if (plainTerm && !Net477Cancelled(cancelFlag)) {
            std::vector<Dav477Entry> entries;
            int code = 0;
            std::wstring daslStatus;
            if (client.SearchDasl(rootPath, term, entries, code, daslStatus)) {
                int filesGrepped = 0, errors = 0;
                for (const Dav477Entry& e : entries) {
                    if (Net477Cancelled(cancelFlag)) break;
                    if ((int)out.size() >= cfg.maxResults) break;
                    if (Lower(Dav477TrimSlash(e.hrefPath)) ==
                        Lower(Dav477TrimSlash(rootPath)))
                        continue;
                    if (!matcher.Match(e.name)) continue;
                    UltraRow row;
                    row.name = e.name;
                    row.dir = base + Dav477TrimSlash(Net477ParentPath(e.hrefPath));
                    row.fullPath = base + Dav477TrimSlash(e.hrefPath);
                    row.ext = e.isDir ? L"" : Net477ExtOf(e.name);
                    row.size = e.size;
                    row.mtime = e.mtime;
                    row.attrs = e.isDir ? FILE_ATTRIBUTE_DIRECTORY
                                        : FILE_ATTRIBUTE_NORMAL;
                    row.isDir = e.isDir;
                    row.statLoaded = e.statLoaded;
                    row.matchWhere = L"WebDAV SEARCH";
                    if (wantContent) {
                        if (e.isDir || !Net477TextLike(e.name)) continue;
                        if (e.statLoaded && e.size > cfg.maxContentBytes) continue;
                        GrepSink sink(contentQuery, cfg.grepOpts, false);
                        int getCode = 0;
                        std::string unused;
                        std::wstring getStatus;
                        ++filesGrepped;
                        if (!client.Request(L"GET", e.hrefPath, L"", "", getCode,
                                            unused, 0, &sink, cfg.maxContentBytes,
                                            getStatus) ||
                            getCode < 200 || getCode >= 300) {
                            ++errors;
                            continue;
                        }
                        if (!sink.Found()) continue;
                        row.matchLine = sink.Line();
                        row.snippet = sink.Snippet();
                        row.matchWhere = L"WebDAV SEARCH content";
                    }
                    out.push_back(row);
                }
                client.Close();
                status = L"WebDAV SEARCH " + client.host + L": " +
                         std::to_wstring(out.size()) + L" result(s) from " +
                         std::to_wstring(entries.size()) + L" server hit(s)";
                if (wantContent)
                    status += L", " + std::to_wstring(filesGrepped) +
                              L" file(s) grepped";
                if (errors)
                    status += L", " + std::to_wstring(errors) + L" error(s)";
                return true;
            }
            // 400/405/501 = no DASL here; anything else also falls through
            // to the walk, which reports auth/transport errors precisely.
        }
    }
    struct DirItem { std::wstring path; int depth; };
    std::vector<DirItem> stack;
    stack.push_back({ rootPath, 0 });
    std::set<std::wstring> visited;
    long long visitedEntries = 0;
    int dirsWalked = 0, filesGrepped = 0, errors = 0;
    bool capped = false, cancelled = false, rootFailed = false;
    std::wstring firstError;
    while (!stack.empty()) {
        if (Net477Cancelled(cancelFlag)) { cancelled = true; break; }
        if ((int)out.size() >= cfg.maxResults) { capped = true; break; }
        DirItem cur = stack.back();
        stack.pop_back();
        std::wstring key = Lower(Dav477TrimSlash(cur.path));
        if (visited.count(key)) continue;
        visited.insert(key);
        std::vector<Dav477Entry> entries;
        std::wstring pfStatus;
        if (!client.Propfind(cur.path, entries, pfStatus)) {
            if (dirsWalked == 0 && visitedEntries == 0) {
                status = pfStatus;
                rootFailed = true;
                break;
            }
            ++errors;
            if (firstError.empty()) firstError = pfStatus;
            continue;
        }
        ++dirsWalked;
        for (const Dav477Entry& e : entries) {
            if (Net477Cancelled(cancelFlag)) { cancelled = true; break; }
            // Skip the collection itself (first response is usually self).
            if (Lower(Dav477TrimSlash(e.hrefPath)) == key) continue;
            if (++visitedEntries > cfg.maxEntries) { capped = true; break; }
            if ((int)out.size() >= cfg.maxResults) { capped = true; break; }
            if (e.isDir && cur.depth < cfg.maxDepth)
                stack.push_back({ e.hrefPath, cur.depth + 1 });
            bool nameOk = matcher.Match(e.name);
            if (!wantContent) {
                if (!nameOk) continue;
                UltraRow row;
                row.name = e.name;
                row.dir = base + Dav477TrimSlash(Net477ParentPath(e.hrefPath));
                row.fullPath = base + Dav477TrimSlash(e.hrefPath);
                row.ext = e.isDir ? L"" : Net477ExtOf(e.name);
                row.size = e.size;
                row.mtime = e.mtime;
                row.attrs = e.isDir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
                row.isDir = e.isDir;
                row.statLoaded = e.statLoaded;
                row.matchWhere = L"WebDAV";
                out.push_back(row);
            } else {
                if (e.isDir || !nameOk) continue;
                if (!Net477TextLike(e.name)) continue;
                if (e.statLoaded && e.size > cfg.maxContentBytes) continue;
                GrepSink sink(contentQuery, cfg.grepOpts, false);
                int code = 0;
                std::string unused;
                std::wstring getStatus;
                ++filesGrepped;
                if (!client.Request(L"GET", e.hrefPath, L"", "", code, unused, 0,
                                    &sink, cfg.maxContentBytes, getStatus) ||
                    code < 200 || code >= 300) {
                    ++errors;
                    if (firstError.empty())
                        firstError = getStatus.empty()
                                         ? L"WebDAV GET code " + std::to_wstring(code)
                                         : getStatus;
                    continue;
                }
                if (!sink.Found()) continue;
                UltraRow row;
                row.name = e.name;
                row.dir = base + Dav477TrimSlash(Net477ParentPath(e.hrefPath));
                row.fullPath = base + Dav477TrimSlash(e.hrefPath);
                row.ext = Net477ExtOf(e.name);
                row.size = e.size;
                row.mtime = e.mtime;
                row.attrs = FILE_ATTRIBUTE_NORMAL;
                row.isDir = false;
                row.statLoaded = e.statLoaded;
                row.matchLine = sink.Line();
                row.snippet = sink.Snippet();
                row.matchWhere = L"WebDAV content";
                out.push_back(row);
            }
        }
    }
    client.Close();
    if (rootFailed) return false;
    status = L"WebDAV " + client.host + L": " + std::to_wstring(out.size()) +
             L" result(s), " + std::to_wstring(visitedEntries) + L" entries in " +
             std::to_wstring(dirsWalked) + L" folder(s)";
    if (wantContent) status += L", " + std::to_wstring(filesGrepped) + L" file(s) grepped";
    if (capped) status += L" (cap reached)";
    if (cancelled) status += L" (cancelled)";
    if (errors) status += L", " + std::to_wstring(errors) + L" error(s): " + firstError;
    return !cancelled;
}

// ============================================================================
// 3. PDF export (minimal valid PDF 1.4, Helvetica / WinAnsi, paginated table)
// ============================================================================
// WinAnsi sanitization: printable ASCII + Latin-1 supplement pass through
// (as single bytes), everything else becomes '?'. PDF string escaping for
// ( ) \ and control chars as octal.
static std::string PdfExp477Escape(const std::wstring& w) {
    std::string out;
    for (wchar_t c : w) {
        unsigned cp = (unsigned)c;
        if (c == L'(' || c == L')' || c == L'\\') {
            out += '\\';
            out += (char)c;
        } else if (cp >= 32 && cp < 127) {
            out += (char)cp;
        } else if (cp >= 0xA0 && cp <= 0xFF) {
            char b[8];
            sprintf_s(b, "\\%03o", cp);
            out += b;
        } else if (cp == L'\t') {
            out += "    ";
        } else {
            out += '?';
        }
    }
    return out;
}
// Truncate to a character budget with an ellipsis marker (ASCII "...").
static std::wstring PdfExp477Clip(const std::wstring& s, size_t maxChars) {
    if (s.size() <= maxChars) return s;
    if (maxChars <= 3) return s.substr(0, maxChars);
    return s.substr(0, maxChars - 3) + L"...";
}
// Build the whole PDF in memory (self-test re-parses it). Letter landscape,
// columns Name | Folder | Size | Modified, header row repeated per page,
// page numbers in the footer. Uncompressed content streams on purpose:
// trivially inspectable and the parent's PDF text extractor reads them.
static std::string PdfExp477Build(const std::vector<UltraRow>& rows,
                                  const std::wstring& title = L"StarDesktop search results") {
    const int pageW = 792, pageH = 612;          // US Letter landscape, points
    const int margin = 36;
    const int rowH = 13;
    const int headerY = pageH - margin - 26;     // baseline of column header
    const int firstRowY = headerY - 16;
    const int lastRowY = margin + 18;
    const int rowsPerPage = imax(1, (firstRowY - lastRowY) / rowH + 1);
    int pages = rows.empty() ? 1
                             : (int)((rows.size() + rowsPerPage - 1) / rowsPerPage);
    // Column x positions / character budgets (Helvetica 8.5pt ~ 4.7pt/char avg;
    // budgets are conservative so text does not run into the next column).
    const int xName = margin, xFolder = margin + 235, xSize = margin + 585,
              xMod = margin + 640;
    std::vector<std::string> pageStreams;
    for (int p = 0; p < pages; ++p) {
        std::string c;
        char buf[256];
        // Title + count
        sprintf_s(buf, "BT /F1 14 Tf %d %d Td (%s) Tj ET\n", margin, pageH - margin,
                  PdfExp477Escape(title).c_str());
        c += buf;
        std::wstring sub = std::to_wstring(rows.size()) + L" result(s)  -  page " +
                           std::to_wstring(p + 1) + L" of " + std::to_wstring(pages);
        sprintf_s(buf, "BT /F1 9 Tf %d %d Td (%s) Tj ET\n", margin, pageH - margin - 14,
                  PdfExp477Escape(sub).c_str());
        c += buf;
        // Column header + rule
        auto headerCell = [&](int x, const char* t) {
            char b[128];
            sprintf_s(b, "BT /F2 9 Tf %d %d Td (%s) Tj ET\n", x, headerY, t);
            c += b;
        };
        headerCell(xName, "Name");
        headerCell(xFolder, "Folder");
        headerCell(xSize, "Size");
        headerCell(xMod, "Modified");
        sprintf_s(buf, "0.6 g %d %d m %d %d l S 0 g\n", margin, headerY - 4,
                  pageW - margin, headerY - 4);
        c += buf;
        size_t begin = (size_t)p * rowsPerPage;
        size_t end = imin(rows.size(), begin + (size_t)rowsPerPage);
        for (size_t i = begin; i < end; ++i) {
            const UltraRow& r = rows[i];
            int y = firstRowY - (int)(i - begin) * rowH;
            auto cell = [&](int x, const std::wstring& t) {
                char b[64];
                sprintf_s(b, "BT /F1 8.5 Tf %d %d Td (", x, y);
                c += b;
                c += PdfExp477Escape(t);
                c += ") Tj ET\n";
            };
            cell(xName, PdfExp477Clip(r.name, 46));
            cell(xFolder, PdfExp477Clip(r.dir, 68));
            cell(xSize, Net477FmtSize(r.size, r.isDir));
            cell(xMod, Net477FmtFileTime(r.mtime));
        }
        if (rows.empty()) {
            sprintf_s(buf, "BT /F1 10 Tf %d %d Td (No results) Tj ET\n", margin, firstRowY);
            c += buf;
        }
        pageStreams.push_back(c);
    }
    // Assemble objects with a correct xref table.
    // 1 Catalog, 2 Pages, 3 Helvetica, 4 Helvetica-Bold,
    // then per page: Page object + content stream object.
    std::string pdf = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
    std::vector<size_t> offsets;
    auto addObj = [&](const std::string& body) {
        offsets.push_back(pdf.size());
        pdf += std::to_string(offsets.size()) + " 0 obj\n" + body + "\nendobj\n";
        return (int)offsets.size();
    };
    // Reserve numbers: catalog=1, pages=2, fonts=3,4, pages start at 5.
    std::string kids;
    for (int p = 0; p < pages; ++p) {
        if (p) kids += " ";
        kids += std::to_string(5 + p * 2) + " 0 R";
    }
    addObj("<< /Type /Catalog /Pages 2 0 R >>");
    addObj("<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(pages) + " >>");
    addObj("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");
    addObj("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>");
    for (int p = 0; p < pages; ++p) {
        int contentObj = 6 + p * 2;
        char b[256];
        sprintf_s(b, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %d %d] "
                     "/Resources << /Font << /F1 3 0 R /F2 4 0 R >> >> "
                     "/Contents %d 0 R >>",
                  pageW, pageH, contentObj);
        addObj(b);
        const std::string& stream = pageStreams[p];
        addObj("<< /Length " + std::to_string(stream.size()) + " >>\nstream\n" +
               stream + "endstream");
    }
    size_t xrefPos = pdf.size();
    int total = (int)offsets.size() + 1;
    pdf += "xref\n0 " + std::to_string(total) + "\n";
    pdf += "0000000000 65535 f \n";
    for (size_t off : offsets) {
        char b[32];
        sprintf_s(b, "%010zu 00000 n \n", off);
        pdf += b;
    }
    pdf += "trailer\n<< /Size " + std::to_string(total) + " /Root 1 0 R >>\n"
           "startxref\n" + std::to_string(xrefPos) + "\n%%EOF\n";
    return pdf;
}
static bool PdfExp477Write(const std::vector<UltraRow>& rows, const std::wstring& outPath) {
    std::string pdf = PdfExp477Build(rows);
    HANDLE f = CreateFileW(outPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(f, pdf.data(), (DWORD)pdf.size(), &written, nullptr) != FALSE &&
              written == pdf.size();
    CloseHandle(f);
    return ok;
}

// ============================================================================
// 4. Full-text content index (opt-in library; parent feeds extracted text)
// ============================================================================
// On-disk format (single file "<dir>\content-index-477.bin", written via a
// temp file + rename; all integers little-endian):
//   char[8]  magic "SDCI477\0"
//   u32      version = 1
//   u32      docCount
//   per doc: u32 pathUtf8Len, pathUtf8, u64 mtime, u64 size,
//            u32 snippetUtf8Len, snippetUtf8 (first <=512 chars of text,
//            whitespace-collapsed), u8 alive (0 = tombstone)
//   u32      termCount
//   per term: u32 termUtf8Len, termUtf8 (lower-case token),
//             u32 postingCount,
//             per posting: u32 docId, u32 posCount, u32 positions[]
// In memory: unordered_map<term, vector<Posting>> + doc table. Positions are
// token indexes within the document, which is what makes phrase queries
// exact. Caps (constructor-tunable): maxDocs / maxTerms / maxPositionsPerDoc
// bound memory; AddOrUpdate reports false when a cap refuses a new doc/term
// (existing docs can always be updated/removed). Thread-safe via a critical
// section around every public operation. Query syntax: bare terms are ANDed;
// "double quoted" spans are phrases. Case-insensitive (tokenizer lower-cases).
struct Ci477Stats {
    size_t docs = 0;        // alive docs
    size_t tombstones = 0;
    size_t terms = 0;
    size_t postings = 0;
    size_t positions = 0;
    ULONGLONG diskBytes = 0;    // 4.78.0: on-disk file size (0 = not saved yet)
    ULONGLONG approxBytes = 0;  // 4.78.0: estimated in-memory footprint
};
struct Ci477QueryOpts {
    int maxResults = 500;
    bool requireAllTerms = true;   // false = OR over bare terms (phrases still exact)
    bool stemming = true;          // 4.78.0: bare terms also match same-stem vocab
};
struct Ci477Index {
    struct Doc {
        std::wstring path;
        ULONGLONG mtime = 0, size = 0;
        std::wstring snippetSrc;
        bool alive = true;
        std::vector<std::wstring> terms;   // unique terms, for removal
    };
    struct Posting {
        uint32_t docId = 0;
        std::vector<uint32_t> positions;
    };
    std::wstring dir_;
    std::wstring filePath_;
    std::vector<Doc> docs_;
    std::unordered_map<std::wstring, uint32_t> docByPath_;   // lower path -> id
    std::unordered_map<std::wstring, std::vector<Posting>> index_;
    size_t maxDocs_ = 200000;
    size_t maxTerms_ = 2000000;
    size_t maxPositionsPerDoc_ = 200000;
    size_t maxTextChars_ = 4u * 1024 * 1024;
    ULONGLONG maxApproxBytes_ = 0;   // 4.78.0: 0 = no size cap
    bool dirty_ = false;
    CRITICAL_SECTION cs_;
    bool csInit_ = false;

    Ci477Index() { InitializeCriticalSection(&cs_); csInit_ = true; }
    ~Ci477Index() { if (csInit_) DeleteCriticalSection(&cs_); }
    Ci477Index(const Ci477Index&) = delete;
    Ci477Index& operator=(const Ci477Index&) = delete;

    struct Guard {
        CRITICAL_SECTION* cs;
        explicit Guard(CRITICAL_SECTION* c) : cs(c) { EnterCriticalSection(cs); }
        ~Guard() { LeaveCriticalSection(cs); }
    };
    // Tokenizer: lower-case alphanumeric runs (Unicode letters/digits kept).
    static std::vector<std::wstring> Tokenize(const std::wstring& text) {
        std::vector<std::wstring> out;
        std::wstring cur;
        for (wchar_t c : text) {
            if (iswalnum(c) || c == L'_') {
                cur.push_back((wchar_t)towlower(c));
            } else if (!cur.empty()) {
                out.push_back(cur);
                cur.clear();
            }
        }
        if (!cur.empty()) out.push_back(cur);
        return out;
    }
    bool Open(const std::wstring& dir) {
        Guard g(&cs_);
        dir_ = dir;
        while (!dir_.empty() && (dir_.back() == L'\\' || dir_.back() == L'/'))
            dir_.pop_back();
        CreateDirectoryW(dir_.c_str(), nullptr);
        filePath_ = dir_ + L"\\content-index-477.bin";
        docs_.clear();
        docByPath_.clear();
        index_.clear();
        dirty_ = false;
        // Missing file = empty index (not an error).
        HANDLE f = CreateFileW(filePath_.c_str(), GENERIC_READ, FILE_SHARE_READ,
                               nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (f == INVALID_HANDLE_VALUE) return true;
        LARGE_INTEGER li = {};
        std::string raw;
        bool ok = GetFileSizeEx(f, &li) && li.QuadPart > 0 &&
                  li.QuadPart < 2LL * 1024 * 1024 * 1024;
        if (ok) {
            raw.resize((size_t)li.QuadPart);
            DWORD rd = 0;
            ok = ReadFile(f, raw.data(), (DWORD)raw.size(), &rd, nullptr) &&
                 rd == raw.size();
        }
        CloseHandle(f);
        if (!ok) return false;
        return LoadFromBytes(raw);
    }
    bool LoadFromBytes(const std::string& raw) {   // caller holds cs_
        size_t pos = 0;
        auto need = [&](size_t n) { return pos + n <= raw.size(); };
        auto u32 = [&](uint32_t& v) {
            if (!need(4)) return false;
            memcpy(&v, raw.data() + pos, 4); pos += 4; return true;
        };
        auto u64 = [&](uint64_t& v) {
            if (!need(8)) return false;
            memcpy(&v, raw.data() + pos, 8); pos += 8; return true;
        };
        auto str = [&](std::wstring& v) {
            uint32_t n = 0;
            if (!u32(n) || !need(n)) return false;
            v = StFromUtf8(raw.substr(pos, n));
            pos += n;
            return true;
        };
        if (!need(8) || memcmp(raw.data(), "SDCI477\0", 8) != 0) return false;
        pos = 8;
        uint32_t version = 0, docCount = 0;
        if (!u32(version) || version != 1 || !u32(docCount)) return false;
        if (docCount > maxDocs_ + 1000000) return false;
        docs_.reserve(docCount);
        for (uint32_t i = 0; i < docCount; ++i) {
            Doc d;
            uint64_t mt = 0, sz = 0;
            if (!str(d.path) || !u64(mt) || !u64(sz) || !str(d.snippetSrc) || !need(1))
                return false;
            d.mtime = mt; d.size = sz;
            d.alive = raw[pos++] != 0;
            docByPath_[Lower(d.path)] = (uint32_t)docs_.size();
            docs_.push_back(std::move(d));
        }
        uint32_t termCount = 0;
        if (!u32(termCount)) return false;
        for (uint32_t i = 0; i < termCount; ++i) {
            std::wstring term;
            uint32_t postingCount = 0;
            if (!str(term) || !u32(postingCount)) return false;
            std::vector<Posting> postings;
            postings.reserve(imin(postingCount, 1000000u));
            for (uint32_t j = 0; j < postingCount; ++j) {
                Posting p;
                uint32_t posCount = 0;
                if (!u32(p.docId) || !u32(posCount) || !need((size_t)posCount * 4))
                    return false;
                p.positions.resize(posCount);
                if (posCount) memcpy(p.positions.data(), raw.data() + pos, posCount * 4);
                pos += (size_t)posCount * 4;
                if (p.docId < docs_.size() && docs_[p.docId].alive)
                    docs_[p.docId].terms.push_back(term);
                postings.push_back(std::move(p));
            }
            index_[term] = std::move(postings);
        }
        return true;
    }
    bool Save() {
        Guard g(&cs_);
        if (filePath_.empty()) return false;
        std::string out;
        out.append("SDCI477\0", 8);
        auto u32 = [&](uint32_t v) { out.append((const char*)&v, 4); };
        auto u64 = [&](uint64_t v) { out.append((const char*)&v, 8); };
        auto str = [&](const std::wstring& v) {
            std::string u = StToUtf8(v);
            u32((uint32_t)u.size());
            out += u;
        };
        u32(1);
        u32((uint32_t)docs_.size());
        for (const Doc& d : docs_) {
            str(d.path);
            u64(d.mtime);
            u64(d.size);
            str(d.snippetSrc);
            out.push_back(d.alive ? '\1' : '\0');
        }
        u32((uint32_t)index_.size());
        for (const auto& kv : index_) {
            str(kv.first);
            u32((uint32_t)kv.second.size());
            for (const Posting& p : kv.second) {
                u32(p.docId);
                u32((uint32_t)p.positions.size());
                if (!p.positions.empty())
                    out.append((const char*)p.positions.data(), p.positions.size() * 4);
            }
        }
        std::wstring tmp = filePath_ + L".tmp";
        HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        bool ok = WriteFile(f, out.data(), (DWORD)out.size(), &written, nullptr) &&
                  written == out.size();
        CloseHandle(f);
        if (!ok) { DeleteFileW(tmp.c_str()); return false; }
        ok = MoveFileExW(tmp.c_str(), filePath_.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        if (ok) dirty_ = false;
        return ok;
    }
    // Explicit load (Open already loads; Load re-reads from disk).
    bool Load() {
        std::wstring dir;
        {
            Guard g(&cs_);
            dir = dir_;
        }
        if (dir.empty()) return false;
        return Open(dir);
    }
    void RemovePostingsLocked(uint32_t docId) {
        if (docId >= docs_.size()) return;
        for (const std::wstring& term : docs_[docId].terms) {
            auto it = index_.find(term);
            if (it == index_.end()) continue;
            auto& vec = it->second;
            vec.erase(std::remove_if(vec.begin(), vec.end(),
                                     [&](const Posting& p) { return p.docId == docId; }),
                      vec.end());
            if (vec.empty()) index_.erase(it);
        }
        docs_[docId].terms.clear();
    }
    // Add or replace one document. extractedText is the parent's job (plain
    // text, Office XML text, PDF text...). Returns false only when a cap
    // refuses a brand-new doc (updates always succeed).
    bool AddOrUpdate(const std::wstring& path, ULONGLONG mtime, ULONGLONG size,
                     const std::wstring& extractedTextIn) {
        Guard g(&cs_);
        std::wstring key = Lower(path);
        auto existing = docByPath_.find(key);
        uint32_t docId;
        if (existing != docByPath_.end()) {
            docId = existing->second;
            RemovePostingsLocked(docId);
        } else {
            size_t alive = 0;
            for (const Doc& d : docs_) if (d.alive) ++alive;
            if (alive >= maxDocs_) return false;
            if (maxApproxBytes_ && ApproxBytesLocked() >= maxApproxBytes_)
                return false;   // 4.78.0 size cap (see SetSizeCapBytes)
            docId = (uint32_t)docs_.size();
            docs_.push_back(Doc());
            docByPath_[key] = docId;
        }
        Doc& doc = docs_[docId];
        doc.path = path;
        doc.mtime = mtime;
        doc.size = size;
        doc.alive = true;
        std::wstring text = extractedTextIn.size() > maxTextChars_
                                ? extractedTextIn.substr(0, maxTextChars_)
                                : extractedTextIn;
        // Snippet source: first 512 chars, whitespace collapsed.
        std::wstring snip;
        bool lastSpace = true;
        for (wchar_t c : text) {
            if (snip.size() >= 512) break;
            if (c == L'\r' || c == L'\n' || c == L'\t' || c == L' ') {
                if (!lastSpace) { snip.push_back(L' '); lastSpace = true; }
            } else {
                snip.push_back(c);
                lastSpace = false;
            }
        }
        doc.snippetSrc = Trim(snip);
        std::vector<std::wstring> toks = Tokenize(text);
        if (toks.size() > maxPositionsPerDoc_) toks.resize(maxPositionsPerDoc_);
        std::unordered_map<std::wstring, std::vector<uint32_t>> perTerm;
        for (size_t i = 0; i < toks.size(); ++i)
            perTerm[toks[i]].push_back((uint32_t)i);
        doc.terms.clear();
        doc.terms.reserve(perTerm.size());
        for (auto& kv : perTerm) {
            auto it = index_.find(kv.first);
            if (it == index_.end()) {
                if (index_.size() >= maxTerms_) continue;   // cap: skip new term
                it = index_.emplace(kv.first, std::vector<Posting>()).first;
            }
            Posting p;
            p.docId = docId;
            p.positions = std::move(kv.second);
            it->second.push_back(std::move(p));
            doc.terms.push_back(kv.first);
        }
        dirty_ = true;
        return true;
    }
    bool Remove(const std::wstring& path) {
        Guard g(&cs_);
        auto it = docByPath_.find(Lower(path));
        if (it == docByPath_.end()) return false;
        uint32_t docId = it->second;
        if (!docs_[docId].alive) return false;
        RemovePostingsLocked(docId);
        docs_[docId].alive = false;      // tombstone keeps docIds stable
        docs_[docId].snippetSrc.clear();
        dirty_ = true;
        return true;
    }
    // True when the stored (mtime,size) differ from the given ones, or the
    // path is unknown -- the parent's incremental-indexing check.
    bool NeedsUpdate(const std::wstring& path, ULONGLONG mtime, ULONGLONG size) {
        Guard g(&cs_);
        auto it = docByPath_.find(Lower(path));
        if (it == docByPath_.end()) return true;
        const Doc& d = docs_[it->second];
        return !d.alive || d.mtime != mtime || d.size != size;
    }
    // Rough in-memory footprint (caller holds cs_): doc table + postings.
    ULONGLONG ApproxBytesLocked() {
        ULONGLONG n = 0;
        for (const Doc& d : docs_)
            n += 128 + (d.path.size() + d.snippetSrc.size()) * 2 +
                 d.terms.size() * 32;
        for (const auto& kv : index_) {
            n += 64 + kv.first.size() * 2;
            for (const Posting& p : kv.second)
                n += 32 + p.positions.size() * 4;
        }
        return n;
    }
    Ci477Stats Stats() {
        Guard g(&cs_);
        Ci477Stats st;
        for (const Doc& d : docs_) (d.alive ? st.docs : st.tombstones)++;
        st.terms = index_.size();
        for (const auto& kv : index_) {
            st.postings += kv.second.size();
            for (const Posting& p : kv.second) st.positions += p.positions.size();
        }
        st.approxBytes = ApproxBytesLocked();
        if (!filePath_.empty()) {
            WIN32_FILE_ATTRIBUTE_DATA fad = {};
            if (GetFileAttributesExW(filePath_.c_str(), GetFileExInfoStandard, &fad))
                st.diskBytes = ((ULONGLONG)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
        }
        return st;
    }
    bool Dirty() { Guard g(&cs_); return dirty_; }
    void SetCaps(size_t maxDocs, size_t maxTerms, size_t maxPositionsPerDoc) {
        Guard g(&cs_);
        if (maxDocs) maxDocs_ = maxDocs;
        if (maxTerms) maxTerms_ = maxTerms;
        if (maxPositionsPerDoc) maxPositionsPerDoc_ = maxPositionsPerDoc;
    }
    // 4.78.0 size cap: AddOrUpdate refuses brand-new docs once the estimated
    // footprint reaches maxBytes (0 = uncapped). Updates/removals always run.
    void SetSizeCapBytes(ULONGLONG maxBytes) {
        Guard g(&cs_);
        maxApproxBytes_ = maxBytes;
    }
    ULONGLONG SizeCapBytes() { Guard g(&cs_); return maxApproxBytes_; }
    // 4.78.0 compaction: drop tombstones, remap docIds, rebuild postings,
    // then rewrite the on-disk file. Returns tombstones dropped.
    size_t Compact() {
        size_t dropped = 0;
        {
            Guard g(&cs_);
            std::vector<uint32_t> remap(docs_.size(), 0xFFFFFFFFu);
            std::vector<Doc> kept;
            kept.reserve(docs_.size());
            for (size_t i = 0; i < docs_.size(); ++i) {
                if (!docs_[i].alive) { ++dropped; continue; }
                remap[i] = (uint32_t)kept.size();
                kept.push_back(std::move(docs_[i]));
            }
            docs_ = std::move(kept);
            docByPath_.clear();
            for (size_t i = 0; i < docs_.size(); ++i)
                docByPath_[Lower(docs_[i].path)] = (uint32_t)i;
            for (auto it = index_.begin(); it != index_.end();) {
                std::vector<Posting> vec;
                vec.reserve(it->second.size());
                for (Posting& p : it->second) {
                    if (p.docId < remap.size() && remap[p.docId] != 0xFFFFFFFFu) {
                        p.docId = remap[p.docId];
                        vec.push_back(std::move(p));
                    }
                }
                if (vec.empty()) it = index_.erase(it);
                else { it->second = std::move(vec); ++it; }
            }
            dirty_ = true;
        }
        Save();
        return dropped;
    }
    // 4.78.0: remove every doc at/under a directory prefix (folder delete
    // or rename-old). Prefix match is case-insensitive, separator-aware.
    size_t RemoveUnderPrefix(const std::wstring& dirPrefix) {
        Guard g(&cs_);
        std::wstring pre = Lower(dirPrefix);
        while (!pre.empty() && (pre.back() == L'\\' || pre.back() == L'/'))
            pre.pop_back();
        if (pre.empty()) return 0;
        size_t removed = 0;
        for (size_t i = 0; i < docs_.size(); ++i) {
            if (!docs_[i].alive) continue;
            std::wstring p = Lower(docs_[i].path);
            if (p == pre || (p.size() > pre.size() &&
                             p.compare(0, pre.size(), pre) == 0 &&
                             (p[pre.size()] == L'\\' || p[pre.size()] == L'/'))) {
                RemovePostingsLocked((uint32_t)i);
                docs_[i].alive = false;
                docs_[i].snippetSrc.clear();
                ++removed;
            }
        }
        if (removed) dirty_ = true;
        return removed;
    }
    // 4.78.0: alive doc paths under a root (periodic reconcile diff).
    void AlivePathsUnder(const std::wstring& dirPrefix,
                         std::vector<std::wstring>& out) {
        Guard g(&cs_);
        std::wstring pre = Lower(dirPrefix);
        while (!pre.empty() && (pre.back() == L'\\' || pre.back() == L'/'))
            pre.pop_back();
        out.clear();
        for (const Doc& d : docs_) {
            if (!d.alive) continue;
            std::wstring p = Lower(d.path);
            if (pre.empty() || p == pre ||
                (p.size() > pre.size() && p.compare(0, pre.size(), pre) == 0 &&
                 (p[pre.size()] == L'\\' || p[pre.size()] == L'/')))
                out.push_back(d.path);
        }
    }
    // Query: bare terms ANDed (or ORed with requireAllTerms=false); each
    // "quoted span" is an exact phrase (consecutive token positions).
    // 4.78.0: bare terms expand over the vocabulary -- stemming-lite
    // (running ~ run), prefix (term*), fuzzy (~term, ~1term, ~2term;
    // bounded edit distance). A doc matches a bare term when it contains
    // any of that term's expansions. Phrases stay exact.
    // Rows carry name/dir/fullPath/ext/size/mtime + snippet + matchWhere.
    bool Query(const std::wstring& needle, const Ci477QueryOpts& opts,
               std::vector<UltraRow>& out) {
        Guard g(&cs_);
        out.clear();
        std::vector<std::vector<std::wstring>> phrases;
        std::vector<Ci478QueryTerm> bare;
        size_t i = 0;
        while (i < needle.size()) {
            while (i < needle.size() && iswspace(needle[i])) ++i;
            if (i >= needle.size()) break;
            if (needle[i] == L'"') {
                size_t end = needle.find(L'"', i + 1);
                std::wstring span = end == std::wstring::npos
                                        ? needle.substr(i + 1)
                                        : needle.substr(i + 1, end - i - 1);
                std::vector<std::wstring> toks = Tokenize(span);
                if (toks.size() == 1) {
                    Ci478QueryTerm qt;
                    qt.text = toks[0];
                    bare.push_back(qt);
                } else if (!toks.empty()) phrases.push_back(toks);
                i = end == std::wstring::npos ? needle.size() : end + 1;
            } else {
                size_t end = i;
                while (end < needle.size() && !iswspace(needle[end])) ++end;
                Ci478QueryTerm qt =
                    Ci478ParseQueryTerm(needle.substr(i, end - i));
                std::vector<std::wstring> toks = Tokenize(qt.text);
                if (toks.size() == 1) {
                    qt.text = toks[0];
                    bare.push_back(qt);
                } else {
                    for (const std::wstring& t : toks) {
                        Ci478QueryTerm e;
                        e.text = t;
                        bare.push_back(e);
                    }
                }
                i = end;
            }
        }
        if (bare.empty() && phrases.empty()) return false;
        // Expand each bare term over the vocabulary (bounded scans with
        // length/prefix pre-filters; caps keep pathological queries cheap).
        std::vector<std::vector<std::wstring>> expansions;
        for (const Ci478QueryTerm& qt : bare) {
            std::vector<std::wstring> exp;
            if (qt.kind == Ci478QueryTerm::Prefix) {
                if (index_.count(qt.text)) exp.push_back(qt.text);
                for (const auto& kv : index_) {
                    if (exp.size() >= 256) break;
                    const std::wstring& v = kv.first;
                    if (v.size() > qt.text.size() &&
                        v.compare(0, qt.text.size(), qt.text) == 0)
                        exp.push_back(v);
                }
            } else if (qt.kind == Ci478QueryTerm::Fuzzy) {
                std::vector<std::pair<int, std::wstring>> scored;
                for (const auto& kv : index_) {
                    const std::wstring& v = kv.first;
                    size_t dl = v.size() > qt.text.size()
                                    ? v.size() - qt.text.size()
                                    : qt.text.size() - v.size();
                    if (dl > (size_t)qt.fuzzyDist) continue;
                    int d = Ci478EditDistanceLE(qt.text, v, qt.fuzzyDist);
                    if (d <= qt.fuzzyDist) scored.push_back({ d, v });
                }
                std::sort(scored.begin(), scored.end(),
                          [](const std::pair<int, std::wstring>& a,
                             const std::pair<int, std::wstring>& b) {
                              return a.first != b.first
                                         ? a.first < b.first
                                         : a.second.size() < b.second.size();
                          });
                for (auto& s : scored) {
                    if (exp.size() >= 256) break;
                    exp.push_back(s.second);
                }
            } else {
                exp.push_back(qt.text);
                if (opts.stemming && qt.text.size() >= 4) {
                    std::wstring stem = Ci478Stem(qt.text);
                    for (const auto& kv : index_) {
                        if (exp.size() >= 64) break;
                        const std::wstring& v = kv.first;
                        if (v == qt.text || v.size() < 3) continue;
                        size_t dl = v.size() > qt.text.size()
                                        ? v.size() - qt.text.size()
                                        : qt.text.size() - v.size();
                        if (dl > 5) continue;
                        if (v.compare(0, 2, qt.text, 0, 2) != 0) continue;
                        if (Ci478Stem(v) == stem) exp.push_back(v);
                    }
                }
            }
            expansions.push_back(std::move(exp));
        }
        // Candidate doc set with hit counts (for OR ranking / AND filtering).
        std::unordered_map<uint32_t, int> hits;
        auto addTermDocs = [&](const std::wstring& term) {
            auto it = index_.find(term);
            if (it == index_.end()) return;
            for (const Posting& p : it->second)
                if (p.docId < docs_.size() && docs_[p.docId].alive) hits[p.docId]++;
        };
        for (const auto& exp : expansions)
            for (const std::wstring& t : exp) addTermDocs(t);
        // Phrase docs: docs where term[k] occurs at pos+k for some pos.
        std::vector<std::set<uint32_t>> phraseDocSets;
        for (const auto& phrase : phrases) {
            std::set<uint32_t> docsForPhrase;
            auto first = index_.find(phrase[0]);
            if (first != index_.end()) {
                // Position sets per doc for the remaining terms.
                std::vector<std::unordered_map<uint32_t, std::set<uint32_t>>> rest;
                bool missing = false;
                for (size_t k = 1; k < phrase.size(); ++k) {
                    auto it = index_.find(phrase[k]);
                    if (it == index_.end()) { missing = true; break; }
                    std::unordered_map<uint32_t, std::set<uint32_t>> byDoc;
                    for (const Posting& p : it->second)
                        byDoc[p.docId].insert(p.positions.begin(), p.positions.end());
                    rest.push_back(std::move(byDoc));
                }
                if (!missing) {
                    for (const Posting& p : first->second) {
                        if (p.docId >= docs_.size() || !docs_[p.docId].alive) continue;
                        for (uint32_t start : p.positions) {
                            bool ok = true;
                            for (size_t k = 1; k < phrase.size() && ok; ++k) {
                                auto dit = rest[k - 1].find(p.docId);
                                if (dit == rest[k - 1].end() ||
                                    !dit->second.count(start + (uint32_t)k))
                                    ok = false;
                            }
                            if (ok) { docsForPhrase.insert(p.docId); break; }
                        }
                    }
                }
            }
            phraseDocSets.push_back(docsForPhrase);
            for (uint32_t docId : docsForPhrase) hits[docId] += 100;  // phrase weight
        }
        std::vector<std::pair<int, uint32_t>> ranked;
        for (const auto& kv : hits) {
            uint32_t docId = kv.first;
            bool ok = true;
            for (const auto& setForPhrase : phraseDocSets)
                if (!setForPhrase.count(docId)) { ok = false; break; }
            if (ok && opts.requireAllTerms && !bare.empty()) {
                // Every bare term must occur in this doc (any expansion).
                for (const auto& exp : expansions) {
                    bool has = false;
                    for (const std::wstring& t : exp) {
                        auto it = index_.find(t);
                        if (it == index_.end()) continue;
                        for (const Posting& p : it->second)
                            if (p.docId == docId) { has = true; break; }
                        if (has) break;
                    }
                    if (!has) { ok = false; break; }
                }
            }
            if (ok) ranked.push_back({ kv.second, docId });
        }
        std::sort(ranked.begin(), ranked.end(),
                  [](const std::pair<int, uint32_t>& a, const std::pair<int, uint32_t>& b) {
                      return a.first != b.first ? a.first > b.first : a.second < b.second;
                  });
        int limit = opts.maxResults > 0 ? opts.maxResults : 500;
        for (const auto& rk : ranked) {
            if ((int)out.size() >= limit) break;
            const Doc& d = docs_[rk.second];
            UltraRow row;
            row.name = FileNameOf(d.path);
            row.dir = Net477ParentPath(d.path);
            if (row.dir.empty()) row.dir = d.path;
            row.fullPath = d.path;
            row.ext = Net477ExtOf(d.path);
            row.size = d.size;
            row.mtime = d.mtime;
            row.attrs = FILE_ATTRIBUTE_NORMAL;
            row.statLoaded = true;
            row.snippet = d.snippetSrc;
            row.matchWhere = L"Content index";
            out.push_back(row);
        }
        return true;
    }
};

// ============================================================================
// 5. Central index server / client (DataCentral-like, LAN only, off by default)
// ============================================================================
// GET /index/search?q=<query>&token=<token>  ->  JSON:
//   {"ok":true,"count":N,"results":[{"name":..,"dir":..,"fullPath":..,
//     "ext":..,"size":N,"mtime":N,"isDir":bool,"snippet":..,"matchLine":N,
//     "matchWhere":..}, ...]}
// The parent supplies the search itself (e.g. over its MFT index snapshot)
// via Index477Provider; it may be called concurrently from client threads,
// so it must be thread-safe (serve from a snapshot / take its own lock).
// Plain HTTP: the token + private-IP source check are the only protection.
// That is a deliberate LAN-only trade-off, labelled Partial in the header.
using Index477Provider =
    std::function<bool(const std::wstring& query, std::vector<UltraRow>& out)>;

static std::string Idx477JsonEscape(const std::wstring& w) {
    std::string utf8 = StToUtf8(w);
    std::string out;
    out.reserve(utf8.size() + 8);
    for (unsigned char c : utf8) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        default:
            if (c < 0x20) {
                char b[8];
                sprintf_s(b, "\\u%04x", c);
                out += b;
            } else out += (char)c;
        }
    }
    return out;
}
static std::string Idx477RowsToJson(const std::vector<UltraRow>& rows) {
    std::string j = "{\"ok\":true,\"count\":" + std::to_string(rows.size()) +
                    ",\"results\":[";
    for (size_t i = 0; i < rows.size(); ++i) {
        const UltraRow& r = rows[i];
        if (i) j += ",";
        j += "{\"name\":\"" + Idx477JsonEscape(r.name) +
             "\",\"dir\":\"" + Idx477JsonEscape(r.dir) +
             "\",\"fullPath\":\"" + Idx477JsonEscape(r.fullPath) +
             "\",\"ext\":\"" + Idx477JsonEscape(r.ext) +
             "\",\"size\":" + std::to_string(r.size) +
             ",\"mtime\":" + std::to_string(r.mtime) +
             ",\"isDir\":" + (r.isDir ? "true" : "false") +
             ",\"snippet\":\"" + Idx477JsonEscape(r.snippet) +
             "\",\"matchLine\":" + std::to_string(r.matchLine) +
             ",\"matchWhere\":\"" + Idx477JsonEscape(r.matchWhere) + "\"}";
    }
    j += "]}";
    return j;
}
// Minimal JSON value parser (objects/arrays/strings/numbers/bools/null,
// \u escapes incl. surrogate pairs, depth-capped). Enough for our protocol
// and tolerant of extra fields from a newer server.
struct Idx477Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool boolean = false;
    double num = 0;
    std::wstring str;
    std::vector<Idx477Json> arr;
    std::vector<std::pair<std::string, Idx477Json>> obj;
    const Idx477Json* Get(const char* key) const {
        if (type != Obj) return nullptr;
        for (const auto& kv : obj) if (kv.first == key) return &kv.second;
        return nullptr;
    }
};
struct Idx477JsonParser {
    const std::string& s;
    size_t pos = 0;
    explicit Idx477JsonParser(const std::string& in) : s(in) {}
    void Ws() {
        while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' ||
                                  s[pos] == '\r' || s[pos] == '\n'))
            ++pos;
    }
    bool ParseStringRaw(std::string& outUtf8) {
        if (pos >= s.size() || s[pos] != '"') return false;
        ++pos;
        outUtf8.clear();
        while (pos < s.size()) {
            char c = s[pos++];
            if (c == '"') return true;
            if (c != '\\') { outUtf8 += c; continue; }
            if (pos >= s.size()) return false;
            char e = s[pos++];
            switch (e) {
            case '"': outUtf8 += '"'; break;
            case '\\': outUtf8 += '\\'; break;
            case '/': outUtf8 += '/'; break;
            case 'n': outUtf8 += '\n'; break;
            case 'r': outUtf8 += '\r'; break;
            case 't': outUtf8 += '\t'; break;
            case 'b': outUtf8 += '\b'; break;
            case 'f': outUtf8 += '\f'; break;
            case 'u': {
                auto hex4 = [&](unsigned& v) {
                    if (pos + 4 > s.size()) return false;
                    v = 0;
                    for (int i = 0; i < 4; ++i) {
                        char h = s[pos++];
                        v <<= 4;
                        if (h >= '0' && h <= '9') v += (unsigned)(h - '0');
                        else if (h >= 'a' && h <= 'f') v += (unsigned)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') v += (unsigned)(h - 'A' + 10);
                        else return false;
                    }
                    return true;
                };
                unsigned cp = 0;
                if (!hex4(cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 <= s.size() &&
                    s[pos] == '\\' && s[pos + 1] == 'u') {
                    size_t save = pos;
                    pos += 2;
                    unsigned lo = 0;
                    if (hex4(lo) && lo >= 0xDC00 && lo <= 0xDFFF)
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    else pos = save;
                }
                std::wstring w;
                if (cp < 0x10000) w.push_back((wchar_t)cp);
                else {
                    cp -= 0x10000;
                    w.push_back((wchar_t)(0xD800 + (cp >> 10)));
                    w.push_back((wchar_t)(0xDC00 + (cp & 0x3FF)));
                }
                outUtf8 += StToUtf8(w);
                break;
            }
            default: return false;
            }
        }
        return false;
    }
    bool ParseValue(Idx477Json& out, int depth) {
        if (depth > 32) return false;
        Ws();
        if (pos >= s.size()) return false;
        char c = s[pos];
        if (c == '{') {
            out.type = Idx477Json::Obj;
            ++pos;
            Ws();
            if (pos < s.size() && s[pos] == '}') { ++pos; return true; }
            for (;;) {
                Ws();
                std::string key;
                if (!ParseStringRaw(key)) return false;
                Ws();
                if (pos >= s.size() || s[pos] != ':') return false;
                ++pos;
                Idx477Json val;
                if (!ParseValue(val, depth + 1)) return false;
                out.obj.push_back({ key, std::move(val) });
                Ws();
                if (pos < s.size() && s[pos] == ',') { ++pos; continue; }
                if (pos < s.size() && s[pos] == '}') { ++pos; return true; }
                return false;
            }
        }
        if (c == '[') {
            out.type = Idx477Json::Arr;
            ++pos;
            Ws();
            if (pos < s.size() && s[pos] == ']') { ++pos; return true; }
            for (;;) {
                Idx477Json val;
                if (!ParseValue(val, depth + 1)) return false;
                out.arr.push_back(std::move(val));
                Ws();
                if (pos < s.size() && s[pos] == ',') { ++pos; continue; }
                if (pos < s.size() && s[pos] == ']') { ++pos; return true; }
                return false;
            }
        }
        if (c == '"') {
            std::string u;
            if (!ParseStringRaw(u)) return false;
            out.type = Idx477Json::Str;
            out.str = StFromUtf8(u);
            return true;
        }
        if (s.compare(pos, 4, "true") == 0) {
            pos += 4; out.type = Idx477Json::Bool; out.boolean = true; return true;
        }
        if (s.compare(pos, 5, "false") == 0) {
            pos += 5; out.type = Idx477Json::Bool; out.boolean = false; return true;
        }
        if (s.compare(pos, 4, "null") == 0) {
            pos += 4; out.type = Idx477Json::Null; return true;
        }
        char* end = nullptr;
        double v = strtod(s.c_str() + pos, &end);
        if (end == s.c_str() + pos) return false;
        pos = (size_t)(end - s.c_str());
        out.type = Idx477Json::Num;
        out.num = v;
        return true;
    }
};
static bool Idx477RowsFromJson(const std::string& json, std::vector<UltraRow>& out) {
    Idx477JsonParser parser(json);
    Idx477Json root;
    if (!parser.ParseValue(root, 0)) return false;
    const Idx477Json* results = root.Get("results");
    if (!results || results->type != Idx477Json::Arr) return false;
    out.clear();
    for (const Idx477Json& item : results->arr) {
        UltraRow row;
        auto getStr = [&](const char* k, std::wstring& v) {
            const Idx477Json* f = item.Get(k);
            if (f && f->type == Idx477Json::Str) v = f->str;
        };
        getStr("name", row.name);
        getStr("dir", row.dir);
        getStr("fullPath", row.fullPath);
        getStr("ext", row.ext);
        getStr("snippet", row.snippet);
        getStr("matchWhere", row.matchWhere);
        const Idx477Json* f = nullptr;
        if ((f = item.Get("size")) && f->type == Idx477Json::Num)
            row.size = (ULONGLONG)(f->num < 0 ? 0 : f->num);
        if ((f = item.Get("mtime")) && f->type == Idx477Json::Num)
            row.mtime = (ULONGLONG)(f->num < 0 ? 0 : f->num);
        if ((f = item.Get("matchLine")) && f->type == Idx477Json::Num)
            row.matchLine = (int)f->num;
        if ((f = item.Get("isDir")) && f->type == Idx477Json::Bool)
            row.isDir = f->boolean;
        row.attrs = row.isDir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
        row.statLoaded = true;
        out.push_back(row);
    }
    return true;
}
static bool Idx477TokenOk(const std::string& provided, const std::string& expected) {
    if (expected.empty()) return false;   // empty token never authenticates
    return Net477ConstTimeEq(provided, expected);
}
// Parse "/index/search?q=..&token=.." (pure; self-tested).
static bool Idx477ParseSearchTarget(const std::string& target, std::wstring& query,
                                    std::string& token) {
    query.clear();
    token.clear();
    size_t q = target.find('?');
    std::string path = q == std::string::npos ? target : target.substr(0, q);
    if (path != "/index/search") return false;
    if (q == std::string::npos) return true;
    std::string qs = target.substr(q + 1);
    size_t pos = 0;
    while (pos <= qs.size()) {
        size_t amp = qs.find('&', pos);
        std::string kv = qs.substr(pos, amp == std::string::npos
                                            ? std::string::npos : amp - pos);
        pos = amp == std::string::npos ? qs.size() + 1 : amp + 1;
        size_t eq = kv.find('=');
        if (eq == std::string::npos) continue;
        std::string key = kv.substr(0, eq);
        std::string val = UrlDecode(kv.substr(eq + 1));
        if (key == "q") query = StFromUtf8(val);
        else if (key == "token") token = val;
    }
    return true;
}

// 4.78.0 target parsing: /index/search?q=&token=[&content=1],
// /index/ping?token=, /admin?token=. Pure; self-tested.
static bool Idx478ParseTarget(const std::string& target, std::string& path,
                              std::wstring& query, std::string& token,
                              bool& content) {
    path.clear();
    query.clear();
    token.clear();
    content = false;
    size_t q = target.find('?');
    path = q == std::string::npos ? target : target.substr(0, q);
    if (path != "/index/search" && path != "/index/ping" && path != "/admin" &&
        path != "/admin/rotate" &&
        path != "/admin/users/add" && path != "/admin/users/revoke" &&
        path != "/index/repl/delta" && path != "/index/repl/snapshot" &&
        path != "/index/repl/push")
        return false;
    if (q == std::string::npos) return true;
    std::string qs = target.substr(q + 1);
    size_t pos = 0;
    while (pos <= qs.size()) {
        size_t amp = qs.find('&', pos);
        std::string kv = qs.substr(pos, amp == std::string::npos
                                            ? std::string::npos : amp - pos);
        pos = amp == std::string::npos ? qs.size() + 1 : amp + 1;
        size_t eq = kv.find('=');
        if (eq == std::string::npos) continue;
        std::string key = kv.substr(0, eq);
        std::string val = UrlDecode(kv.substr(eq + 1));
        if (key == "q") query = StFromUtf8(val);
        else if (key == "token") token = val;
        else if (key == "content") content = val == "1" || val == "true";
    }
    return true;
}
// Extract token= from an application/x-www-form-urlencoded body (rotate).
static std::string Idx478FormToken(const std::string& body) {
    size_t pos = 0;
    while (pos <= body.size()) {
        size_t amp = body.find('&', pos);
        std::string kv = body.substr(pos, amp == std::string::npos
                                              ? std::string::npos : amp - pos);
        pos = amp == std::string::npos ? body.size() + 1 : amp + 1;
        if (kv.compare(0, 6, "token=") == 0) return UrlDecode(kv.substr(6));
    }
    return "";
}

// ---- server ------------------------------------------------------------------
static volatile LONG g_idx477Running = 0;
static SOCKET g_idx477Listen = INVALID_SOCKET;
static HANDLE g_idx477Thread = nullptr;
static CRITICAL_SECTION g_idx477Cs;
static volatile LONG g_idx477CsInit = 0;
static std::wstring g_idx477Token;
static Index477Provider g_idx477Provider;
static int g_idx477Port = 0;
// 4.78.0: shared full-text provider (null = content endpoint answers
// "content-not-enabled"), token-rotate callback (parent persists the new
// token and returns it; empty return = rotation refused), TLS display info
// for the admin page, and the clients-seen table.
static Index477Provider g_idx478ContentProvider;
static std::function<std::wstring()> g_idx478RotateCb;
static std::wstring g_idx478Fingerprint;
static int g_idx478TlsPort = 0;
static std::vector<Idx478ClientSeen> g_idx478Clients;
static void Idx478NoteClient(const std::string& ip, const char* kind) {
    EnterCriticalSection(&g_idx477Cs);
    std::wstring wip = Net477DecodeRemote(ip);
    for (auto& c : g_idx478Clients) {
        if (c.ip == wip) {
            c.queries++;
            c.lastKind = Net477DecodeRemote(kind);
            LeaveCriticalSection(&g_idx477Cs);
            return;
        }
    }
    if (g_idx478Clients.size() < 128) {
        Idx478ClientSeen c;
        c.ip = wip;
        c.queries = 1;
        c.lastKind = Net477DecodeRemote(kind);
        g_idx478Clients.push_back(c);
    }
    LeaveCriticalSection(&g_idx477Cs);
}
static void Idx477EnsureCs() {
    if (InterlockedCompareExchange(&g_idx477CsInit, 1, 0) == 0)
        InitializeCriticalSection(&g_idx477Cs);
}
static bool Idx477ServerRunning() {
    return InterlockedCompareExchange(&g_idx477Running, 0, 0) != 0;
}
// 4.78.0 server configuration (safe to call before/while serving).
static void Idx478SetContentProvider(Index477Provider provider) {
    Idx477EnsureCs();
    EnterCriticalSection(&g_idx477Cs);
    g_idx478ContentProvider = std::move(provider);
    LeaveCriticalSection(&g_idx477Cs);
}
static bool Idx478ContentEnabled() {
    Idx477EnsureCs();
    EnterCriticalSection(&g_idx477Cs);
    bool on = g_idx478ContentProvider != nullptr;
    LeaveCriticalSection(&g_idx477Cs);
    return on;
}
static void Idx478SetRotateCallback(std::function<std::wstring()> cb) {
    Idx477EnsureCs();
    EnterCriticalSection(&g_idx477Cs);
    g_idx478RotateCb = std::move(cb);
    LeaveCriticalSection(&g_idx477Cs);
}
static void Idx478SetTlsInfo(int tlsPort, const std::wstring& fingerprint) {
    Idx477EnsureCs();
    EnterCriticalSection(&g_idx477Cs);
    g_idx478TlsPort = tlsPort;
    g_idx478Fingerprint = fingerprint;
    LeaveCriticalSection(&g_idx477Cs);
}
// Swap the live server token (rotation): old token stops working at once.
static void Idx478ServerSetToken(const std::wstring& token) {
    Idx477EnsureCs();
    EnterCriticalSection(&g_idx477Cs);
    g_idx477Token = token;
    LeaveCriticalSection(&g_idx477Cs);
}
static std::vector<Idx478ClientSeen> Idx478ClientsSeen() {
    Idx477EnsureCs();
    EnterCriticalSection(&g_idx477Cs);
    std::vector<Idx478ClientSeen> out = g_idx478Clients;
    LeaveCriticalSection(&g_idx477Cs);
    return out;
}
// 4.78.0 transport-abstract connection handler: the plain listener below
// and the TLS listener in feat_v477_integrate.h (AirBridge Schannel server
// helpers, declared after this header) both funnel here. recvFn returns
// >0 bytes / 0 close / <0 error; sendFn sends all or returns false.
// Endpoints (token + private-IP always required):
//   GET  /index/search?q=&token=[&content=1]  name or shared full-text
//   GET  /index/ping?token=                   {ok,content,tls}
//   GET  /admin?token=                        HTML: clients, rotate form
//   POST /admin/rotate  (token= in body)      rotates, shows new token once
using Idx478RecvFn = std::function<int(char*, int)>;
using Idx478SendFn = std::function<bool(const char*, size_t)>;
static void Idx478SendResponse(const Idx478SendFn& sendFn, int code,
                               const char* contentType, const std::string& body) {
    const char* reason = code == 200 ? "OK" : code == 401 ? "Unauthorized" :
                         code == 403 ? "Forbidden" : code == 404 ? "Not Found" :
                         code == 405 ? "Method Not Allowed" : "Error";
    std::string head = "HTTP/1.1 " + std::to_string(code) + " " + reason +
                       "\r\nContent-Type: " + contentType +
                       "\r\nContent-Length: " + std::to_string(body.size()) +
                       "\r\nConnection: close\r\n\r\n";
    std::string all = head + body;
    sendFn(all.data(), all.size());
}
static void Idx478SendJson(const Idx478SendFn& sendFn, int code,
                           const std::string& body) {
    Idx478SendResponse(sendFn, code, "application/json; charset=utf-8", body);
}
#define SD481_IDXAUTH_DEFINED
enum class Idx481Auth : int { Deny, Master, User };   // 4.81.0 feat_v481_net2.h
static Idx481Auth Idx481Authorize(const std::string&,
    const std::wstring&, const std::string&, std::wstring*);
static std::string Net481BearerToken(const std::string&);
static bool Repl482HttpPath(const std::string&);   // 4.82.0 replication
#define SD482_REPLAUTH_DEFINED
enum class Repl482Auth : int { Deny, Master, Repl };
static Repl482Auth Repl482AuthorizeHttp(const std::string&,
    const std::wstring&);
static bool Repl482HandleHttp(const std::string&, const std::string&,
    const std::string&, const std::string&,
    const std::function<bool(const char*, size_t)>&);
static std::string Idx481AdminHtmlWithUsers(const std::wstring&,
    int, bool, bool, const std::wstring&,
    const std::vector<Idx478ClientSeen>&, const std::wstring&);
static bool Idx481HandleAdminUsersPost(const std::string&,
    const std::string&, const std::wstring&,
    const std::function<bool(const char*, size_t)>&);
static void Idx478HandleConnection(const Idx478RecvFn& recvFn,
                                   const Idx478SendFn& sendFn,
                                   const std::string& ip, bool tls) {
    Idx477EnsureCs();
    std::string req;
    char tmp[8192];
    while (req.find("\r\n\r\n") == std::string::npos && req.size() < 16384) {
        int n = recvFn(tmp, sizeof(tmp));
        if (n <= 0) return;
        req.append(tmp, (size_t)n);
    }
    size_t headEnd = req.find("\r\n\r\n");
    if (headEnd == std::string::npos) {
        Idx478SendJson(sendFn, 404, "{\"ok\":false,\"error\":\"bad request\"}");
        return;
    }
    std::string method, target;
    {
        size_t sp1 = req.find(' ');
        size_t sp2 = sp1 == std::string::npos ? sp1 : req.find(' ', sp1 + 1);
        if (sp1 == std::string::npos || sp2 == std::string::npos) {
            Idx478SendJson(sendFn, 404, "{\"ok\":false,\"error\":\"bad request\"}");
            return;
        }
        method = req.substr(0, sp1);
        target = req.substr(sp1 + 1, sp2 - sp1 - 1);
    }
    if (!Net477IsPrivateIp(ip)) {
        Idx478SendJson(sendFn, 403,
                       "{\"ok\":false,\"error\":\"private network only\"}");
        return;
    }
    std::string path;
    std::wstring query;
    std::string token;
    bool content = false;
    if (!Idx478ParseTarget(target, path, query, token, content)) {
        Idx478SendJson(sendFn, 404, "{\"ok\":false,\"error\":\"not found\"}");
        return;
    }
    // POST body (admin rotate form): read Content-Length bytes.
    std::string body = req.substr(headEnd + 4);
    if (method == "POST") {
        size_t cl = 0;
        std::string headLower = Net477LowerA(req.substr(0, headEnd));
        size_t at = headLower.find("content-length:");
        if (at != std::string::npos)
            cl = (size_t)atol(headLower.c_str() + at + 15);
        size_t clCap = path == "/index/repl/push"   // 4.82.0
                           ? 40u * 1024 * 1024 : 65536;
        if (cl > clCap) cl = clCap;
        while (body.size() < cl) {
            int n = recvFn(tmp, sizeof(tmp));
            if (n <= 0) break;
            body.append(tmp, (size_t)n);
        }
        if (token.empty()) token = Idx478FormToken(body);
    } else if (method != "GET") {
        Idx478SendJson(sendFn, 405, "{\"ok\":false,\"error\":\"GET/POST only\"}");
        return;
    }
    std::wstring expectToken;
    Index477Provider provider, contentProvider;
    std::function<std::wstring()> rotateCb;
    std::wstring fingerprint;
    int tlsPort = 0, plainPort = 0;
    EnterCriticalSection(&g_idx477Cs);
    expectToken = g_idx477Token;
    provider = g_idx477Provider;
    contentProvider = g_idx478ContentProvider;
    rotateCb = g_idx478RotateCb;
    fingerprint = g_idx478Fingerprint;
    tlsPort = g_idx478TlsPort;
    plainPort = g_idx477Port;
    LeaveCriticalSection(&g_idx477Cs);
    if (token.empty()) token = Net481BearerToken(req);   // 4.81.0 Bearer alternative
    std::wstring authUser;
    bool authed = Repl482HttpPath(path)   // 4.82.0 replication scope
        ? Repl482AuthorizeHttp(token, expectToken) != Repl482Auth::Deny
        : Idx481Authorize(token, expectToken, path, &authUser) !=
              Idx481Auth::Deny;
    if (!authed) {
        Idx478SendJson(sendFn, 401, "{\"ok\":false,\"error\":\"bad token\"}");
        return;
    }
    if (Repl482HttpPath(path)) {
        Idx478NoteClient(ip, "repl");
        Repl482HandleHttp(path, method, target, body, sendFn);
        return;
    }
    if (path == "/index/ping") {
        Idx478NoteClient(ip, "ping");
        Idx478SendJson(sendFn, 200,
                       std::string("{\"ok\":true,\"content\":") +
                           (contentProvider ? "true" : "false") +
                           ",\"tls\":" + (tls ? "true" : "false") + "}");
        return;
    }
    if (path == "/admin") {
        if (method != "GET") {
            Idx478SendJson(sendFn, 405, "{\"ok\":false,\"error\":\"GET only\"}");
            return;
        }
        Idx478NoteClient(ip, "admin");
        wchar_t hostBuf[256] = {};
        DWORD hostLen = 256;
        GetComputerNameW(hostBuf, &hostLen);
        Idx478SendResponse(
            sendFn, 200, "text/html; charset=utf-8",
            Idx481AdminHtmlWithUsers(hostBuf, tls ? tlsPort : plainPort, tls,
                            contentProvider != nullptr, fingerprint,
                            Idx478ClientsSeen(), expectToken));
        return;
    }
    if (path == "/admin/users/add" || path == "/admin/users/revoke") {   // 4.81.0
        if (method != "POST") {
            Idx478SendJson(sendFn, 405, "{\"ok\":false,\"error\":\"POST only\"}");
            return;
        }
        Idx478NoteClient(ip, "admin");
        Idx481HandleAdminUsersPost(path, body, expectToken, sendFn);
        return;
    }
    if (path == "/admin/rotate") {
        if (method != "POST") {
            Idx478SendJson(sendFn, 405, "{\"ok\":false,\"error\":\"POST only\"}");
            return;
        }
        Idx478NoteClient(ip, "admin");
        std::wstring fresh = rotateCb ? rotateCb() : std::wstring();
        if (fresh.empty()) {
            Idx478SendResponse(sendFn, 200, "text/html; charset=utf-8",
                               "<!doctype html><html><body><h1>Rotation "
                               "refused</h1><p>Token rotation is not enabled "
                               "on this host.</p></body></html>");
            return;
        }
        // The callback persists + swaps the live token; show it once here.
        Idx478SendResponse(
            sendFn, 200, "text/html; charset=utf-8",
            "<!doctype html><html><head><meta charset=\"utf-8\"></head><body>"
            "<h1>Token rotated</h1><p>New server token (shown once; update "
            "every remote with <code>:indexserver remotes add</code>):</p>"
            "<pre>" +
                Idx478HtmlEscape(fresh) +
                "</pre><p>The old token no longer works.</p></body></html>");
        return;
    }
    // /index/search
    if (method != "GET") {
        Idx478SendJson(sendFn, 405, "{\"ok\":false,\"error\":\"GET only\"}");
        return;
    }
    if (query.size() > 512) query.resize(512);
    if (content && !contentProvider) {
        Idx478NoteClient(ip, "content");
        Idx478SendJson(sendFn, 200,
                       "{\"ok\":false,\"error\":\"content-not-enabled\","
                       "\"count\":0,\"results\":[]}");
        return;
    }
    Idx478NoteClient(ip, content ? "content" : "name");
    Index477Provider use = content ? contentProvider : provider;
    std::vector<UltraRow> rows;
    bool ok = use && use(query, rows);
    if (!ok) {
        Idx478SendJson(sendFn, 200, "{\"ok\":false,\"count\":0,\"results\":[]}");
        return;
    }
    if (rows.size() > 500) rows.resize(500);
    Idx478SendJson(sendFn, 200, Idx477RowsToJson(rows));
}
struct Idx477Conn { SOCKET s; std::string ip; };
static DWORD WINAPI Idx477ConnThread(LPVOID param) {
    Idx477Conn* conn = (Idx477Conn*)param;
    SOCKET s = conn->s;
    std::string ip = conn->ip;
    delete conn;
    DWORD to = 10000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof(to));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&to, sizeof(to));
    Idx478HandleConnection(
        [s](char* buf, int cap) {
            int n = recv(s, buf, cap, 0);
            return n == SOCKET_ERROR ? -1 : n;
        },
        [s](const char* data, size_t len) {
            size_t sent = 0;
            while (sent < len) {
                int n = send(s, data + sent, (int)(len - sent), 0);
                if (n <= 0) return false;
                sent += (size_t)n;
            }
            return true;
        },
        ip, false);
    closesocket(s);
    return 0;
}
static DWORD WINAPI Idx477ServerThread(LPVOID) {
    while (Idx477ServerRunning()) {
        SOCKET ls = g_idx477Listen;
        if (ls == INVALID_SOCKET) break;
        fd_set rf;
        FD_ZERO(&rf);
        FD_SET(ls, &rf);
        timeval tv = { 1, 0 };
        if (select(0, &rf, nullptr, nullptr, &tv) <= 0) continue;
        sockaddr_in from = {};
        int flen = sizeof(from);
        SOCKET cs = accept(ls, (sockaddr*)&from, &flen);
        if (cs == INVALID_SOCKET) continue;
        char ipbuf[64] = {};
        inet_ntop(AF_INET, &from.sin_addr, ipbuf, sizeof(ipbuf));
        Idx477Conn* conn = new Idx477Conn{ cs, ipbuf };
        HANDLE th = CreateThread(nullptr, 0, Idx477ConnThread, conn, 0, nullptr);
        if (th) CloseHandle(th);
        else { closesocket(cs); delete conn; }
    }
    return 0;
}
// Start the central index server (default port 8975). Refuses an empty token
// (never serve unauthenticated) and refuses to start twice. Bind is done
// synchronously so a port clash is reported by the false return.
static bool Idx477ServerStart(int port, std::wstring token, Index477Provider provider) {
    Idx477EnsureCs();
    if (port <= 0) port = 8975;
    if (token.empty() || !provider) return false;
    if (Idx477ServerRunning()) return false;
    if (!Net477WsaEnsure()) return false;
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) return false;
    int opt = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons((u_short)port);
    if (bind(ls, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR ||
        listen(ls, 16) == SOCKET_ERROR) {
        closesocket(ls);
        return false;
    }
    EnterCriticalSection(&g_idx477Cs);
    g_idx477Token = token;
    g_idx477Provider = std::move(provider);
    g_idx477Port = port;
    LeaveCriticalSection(&g_idx477Cs);
    g_idx477Listen = ls;
    InterlockedExchange(&g_idx477Running, 1);
    g_idx477Thread = CreateThread(nullptr, 0, Idx477ServerThread, nullptr, 0, nullptr);
    if (!g_idx477Thread) {
        InterlockedExchange(&g_idx477Running, 0);
        closesocket(ls);
        g_idx477Listen = INVALID_SOCKET;
        return false;
    }
    return true;
}
static void Idx477ServerStop() {
    if (!Idx477ServerRunning() && !g_idx477Thread) return;
    InterlockedExchange(&g_idx477Running, 0);
    if (g_idx477Listen != INVALID_SOCKET) {
        closesocket(g_idx477Listen);
        g_idx477Listen = INVALID_SOCKET;
    }
    if (g_idx477Thread) {
        WaitForSingleObject(g_idx477Thread, 3000);
        CloseHandle(g_idx477Thread);
        g_idx477Thread = nullptr;
    }
    Idx477EnsureCs();
    EnterCriticalSection(&g_idx477Cs);
    g_idx477Token.clear();
    g_idx477Provider = nullptr;
    g_idx477Port = 0;
    LeaveCriticalSection(&g_idx477Cs);
}
// Query a remote central index. Rows are marked: matchWhere "Index @ host"
// and dir prefixed "[host] " so the UI can show provenance (fullPath keeps
// the remote machine's own path). Token never appears in status.
// 4.78.0 options: TLS (self-signed server cert, manual validation + optional
// SHA-1 pin), shared full-text content query. When the host has content
// sharing off, status says so explicitly and the call returns false.
struct Idx478RemoteOpts {
    bool tls = false;
    bool content = false;
    std::wstring pin;           // optional cert SHA-1 fingerprint pin
    std::string* rawJsonOut = nullptr;   // for the stale-result cache
};
static bool Idx478QueryRemote(const std::wstring& host, int port,
                              const std::wstring& token,
                              const std::wstring& query,
                              const Idx478RemoteOpts& opts,
                              std::vector<UltraRow>& out,
                              std::wstring& status, int timeoutMs = 15000) {
    if (port <= 0) port = opts.tls ? 8977 : 8975;
    Net477Sock sock;
    if (!sock.Connect(host, port, timeoutMs, status)) return false;
    if (opts.tls) {
        sock.tlsManualValidation = true;   // self-signed LAN cert (see pin)
        if (!sock.StartTls(host, status)) {
            status = L"Central index TLS failed for " + host + L": " + status;
            return false;
        }
        if (!opts.pin.empty()) {
            std::wstring peer = sock.PeerCertSha1Hex();
            if (peer.empty() || !Idx478FingerprintEq(peer, opts.pin)) {
                status = L"Central index TLS certificate pin mismatch for " +
                         host + L" (refusing; check :indexserver status on "
                                L"the host)";
                return false;
            }
        }
    }
    std::string req = "GET /index/search?q=" + UrlEncode(StToUtf8(query)) +
                      "&token=" + UrlEncode(StToUtf8(token)) +
                      (opts.content ? "&content=1" : "") +
                      " HTTP/1.1\r\nHost: " + StToUtf8(host) +
                      "\r\nAccept: application/json\r\nConnection: close\r\n\r\n";
    if (!sock.SendAll(req)) {
        status = L"Central index request send failed";
        return false;
    }
    std::string resp;
    char tmp[32768];
    for (;;) {
        int n = sock.RecvSome(tmp, sizeof(tmp));
        if (n < 0) { status = L"Central index response read failed"; return false; }
        if (n == 0) break;
        resp.append(tmp, (size_t)n);
        if (resp.size() > 16u * 1024 * 1024) {
            status = L"Central index response too large";
            return false;
        }
    }
    sock.Close();
    size_t headEnd = resp.find("\r\n\r\n");
    if (headEnd == std::string::npos) {
        status = L"Central index sent a malformed response";
        return false;
    }
    int code = 0;
    if (sscanf_s(resp.c_str(), "HTTP/%*s %d", &code) != 1) code = 0;
    std::string body = resp.substr(headEnd + 4);
    if (code == 401) { status = L"Central index rejected the token"; return false; }
    if (code == 403) { status = L"Central index refused this network (private IP only)"; return false; }
    if (code != 200) {
        status = L"Central index returned HTTP " + std::to_wstring(code);
        return false;
    }
    if (body.find("\"content-not-enabled\"") != std::string::npos) {
        status = L"Central index " + host +
                 L" does not share full-text content (host: :indexserver "
                 L"content on)";
        return false;
    }
    if (!Idx477RowsFromJson(body, out)) {
        status = L"Central index response was not valid result JSON";
        return false;
    }
    if (opts.rawJsonOut) *opts.rawJsonOut = body;
    for (UltraRow& r : out) {
        r.matchWhere = (opts.content ? L"Content index @ " : L"Index @ ") + host;
        if (r.dir.rfind(L"[", 0) != 0) r.dir = L"[" + host + L"] " + r.dir;
    }
    status = L"Central index " + host + L":" + std::to_wstring(port) +
             (opts.tls ? L" (TLS)" : L"") + L": " +
             std::to_wstring(out.size()) + L" result(s)";
    return true;
}
static bool Idx477QueryRemote(const std::wstring& host, int port,
                             const std::wstring& token, const std::wstring& query,
                             std::vector<UltraRow>& out, std::wstring& status,
                             int timeoutMs = 15000) {
    return Idx478QueryRemote(host, port, token, query, Idx478RemoteOpts(), out,
                             status, timeoutMs);
}

// ============================================================================
// 6. OAuth2 device-code + Microsoft Graph search (4.78.0, opt-in)
// ============================================================================
// HTTPS via WinInet (system TLS validation, redirects followed) -- the same
// transport as WebDAV, which is how Dav477Client already does https today.
// No client secret anywhere: device-code flow needs only a public client id
// (the user's own Azure app registration, configured by command/registry).
// Tenant limits, stated in command help too: the app registration needs
// delegated Files.Read.All / Sites.Read.All (Graph search over driveItem),
// admin consent may be required by tenant policy, and conditional-access /
// MFA policies can block device-code sign-in entirely. Tokens are stored by
// the parent (DPAPI-protected in feat_v477_integrate.h), never logged here.
struct Https478Result {
    int code = 0;
    std::string body;
};
// One HTTPS/HTTP request. `headers` is a full header block (may be empty).
// grepSink (optional) streams the body instead of collecting it.
static bool Https478Request(const wchar_t* method, const std::wstring& url,
                            const std::wstring& headers,
                            const std::string& body, size_t bodyCap,
                            Https478Result& out, std::wstring& status,
                            GrepSink* grepSink = nullptr,
                            ULONGLONG grepCap = 0, int timeoutMs = 30000) {
    out = Https478Result();
    bool https = false;
    std::wstring host, path;
    int port = 0;
    {
        // Split preserving the query string (download URLs carry one).
        std::wstring u = Trim(url);
        size_t schemeEnd = u.find(L"://");
        if (schemeEnd == std::wstring::npos) {
            status = L"URL must start with http:// or https://";
            return false;
        }
        std::wstring scheme = Lower(u.substr(0, schemeEnd));
        if (scheme == L"https") https = true;
        else if (scheme != L"http") { status = L"unsupported URL scheme"; return false; }
        std::wstring rest = u.substr(schemeEnd + 3);
        size_t slash = rest.find(L'/');
        std::wstring authority =
            slash == std::wstring::npos ? rest : rest.substr(0, slash);
        path = slash == std::wstring::npos ? L"/" : rest.substr(slash);
        size_t at = authority.rfind(L'@');
        if (at != std::wstring::npos) authority = authority.substr(at + 1);
        if (authority.empty()) { status = L"URL has no host"; return false; }
        if (authority[0] == L'[') {
            size_t close = authority.find(L']');
            if (close == std::wstring::npos) { status = L"bad IPv6 host"; return false; }
            host = authority.substr(1, close - 1);
            if (close + 1 < authority.size() && authority[close + 1] == L':')
                port = _wtoi(authority.substr(close + 2).c_str());
        } else {
            size_t colon = authority.rfind(L':');
            if (colon != std::wstring::npos) {
                host = authority.substr(0, colon);
                port = _wtoi(authority.substr(colon + 1).c_str());
            } else host = authority;
        }
        if (port <= 0) port = https ? 443 : 80;
        if (path.empty()) path = L"/";
    }
    HINTERNET session = InternetOpenW(L"StarDesktop/4.78",
                                      INTERNET_OPEN_TYPE_PRECONFIG, nullptr,
                                      nullptr, 0);
    if (!session) { status = L"WinInet unavailable"; return false; }
    DWORD to = (DWORD)(timeoutMs > 0 ? timeoutMs : 30000);
    InternetSetOptionW(session, INTERNET_OPTION_CONNECT_TIMEOUT, &to, sizeof(to));
    InternetSetOptionW(session, INTERNET_OPTION_RECEIVE_TIMEOUT, &to, sizeof(to));
    InternetSetOptionW(session, INTERNET_OPTION_SEND_TIMEOUT, &to, sizeof(to));
    HINTERNET conn = InternetConnectW(session, host.c_str(), (INTERNET_PORT)port,
                                      nullptr, nullptr, INTERNET_SERVICE_HTTP,
                                      0, 0);
    if (!conn) {
        status = L"connect failed for " + host;
        InternetCloseHandle(session);
        return false;
    }
    DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE;
    if (https) flags |= INTERNET_FLAG_SECURE;
    HINTERNET req = HttpOpenRequestW(conn, method, path.c_str(), nullptr,
                                     nullptr, nullptr, flags, 0);
    if (!req) {
        status = L"request setup failed for " + host;
        InternetCloseHandle(conn);
        InternetCloseHandle(session);
        return false;
    }
    InternetSetOptionW(req, INTERNET_OPTION_RECEIVE_TIMEOUT, &to, sizeof(to));
    InternetSetOptionW(req, INTERNET_OPTION_SEND_TIMEOUT, &to, sizeof(to));
    BOOL sent = HttpSendRequestW(
        req, headers.empty() ? nullptr : headers.c_str(), (DWORD)headers.size(),
        body.empty() ? nullptr : (LPVOID)body.data(), (DWORD)body.size());
    if (!sent) {
        status = L"HTTPS request to " + host + L" failed (WinInet error " +
                 std::to_wstring(GetLastError()) + L")";
        InternetCloseHandle(req);
        InternetCloseHandle(conn);
        InternetCloseHandle(session);
        return false;
    }
    DWORD code = 0, codeLen = sizeof(code);
    HttpQueryInfoW(req, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &code,
                   &codeLen, nullptr);
    out.code = (int)code;
    bool readOk = true;
    ULONGLONG seen = 0;
    std::vector<char> buf(65536);
    for (;;) {
        DWORD rd = 0;
        if (!InternetReadFile(req, buf.data(), (DWORD)buf.size(), &rd)) {
            readOk = false;
            break;
        }
        if (rd == 0) break;
        seen += rd;
        if (grepSink) {
            if (!grepSink->Write((const BYTE*)buf.data(), rd)) break;
            if (grepCap && seen >= grepCap) break;
        } else {
            out.body.append(buf.data(), rd);
            if (out.body.size() > bodyCap) { readOk = false; break; }
        }
    }
    InternetCloseHandle(req);
    InternetCloseHandle(conn);
    InternetCloseHandle(session);
    if (grepSink) grepSink->Finish();
    if (!readOk && !grepSink) {
        status = L"response read failed from " + host;
        return false;
    }
    return true;
}
static std::wstring OAuth478Authority(const std::wstring& tenant) {
    std::wstring t = Trim(tenant);
    if (t.empty()) t = L"common";
    return L"https://login.microsoftonline.com/" + t + L"/oauth2/v2.0";
}
// Step 1: request a device code. The user enters userCode at
// verificationUri (microsoft.com/devicelogin).
static bool OAuth478RequestDeviceCode(const std::wstring& clientId,
                                      const std::wstring& tenant,
                                      const std::wstring& scope,
                                      OAuth478DeviceCode& out,
                                      std::wstring& status) {
    Https478Result r;
    if (!Https478Request(L"POST", OAuth478Authority(tenant) + L"/devicecode",
                         L"Content-Type: application/x-www-form-urlencoded\r\n",
                         OAuth478DeviceCodeBody(clientId, scope),
                         1024 * 1024, r, status))
        return false;
    std::wstring error;
    if (!OAuth478ParseDeviceCode(r.body, out, error)) {
        status = L"Device-code request failed (HTTP " + std::to_wstring(r.code) +
                 L")" + (error.empty() ? L"" : L": " + error) +
                 L" -- check the client id and tenant; the app registration "
                 L"must allow public-client (device code) flows.";
        return false;
    }
    return true;
}
// Step 2 (single poll; caller repeats at intervalSec until expiry).
// Returns true only when tokens were issued; tokens.pending/slowDown tell
// the caller to keep waiting.
static bool OAuth478PollToken(const std::wstring& clientId,
                              const std::wstring& tenant,
                              const std::wstring& deviceCode,
                              OAuth478Tokens& tokens, std::wstring& status) {
    Https478Result r;
    if (!Https478Request(L"POST", OAuth478Authority(tenant) + L"/token",
                         L"Content-Type: application/x-www-form-urlencoded\r\n",
                         OAuth478TokenPollBody(clientId, deviceCode),
                         1024 * 1024, r, status))
        return false;
    std::wstring error;
    if (OAuth478ParseTokenResponse(r.body, tokens, error)) return true;
    if (tokens.pending || tokens.slowDown) {
        status = L"waiting for sign-in";
        return false;
    }
    status = L"Sign-in failed (HTTP " + std::to_wstring(r.code) + L")" +
             (error.empty() ? L"" : L": " + error);
    return false;
}
static bool OAuth478RefreshToken(const std::wstring& clientId,
                                 const std::wstring& tenant,
                                 const std::wstring& refreshToken,
                                 const std::wstring& scope,
                                 OAuth478Tokens& tokens, std::wstring& status) {
    Https478Result r;
    if (!Https478Request(L"POST", OAuth478Authority(tenant) + L"/token",
                         L"Content-Type: application/x-www-form-urlencoded\r\n",
                         OAuth478RefreshBody(clientId, refreshToken, scope),
                         1024 * 1024, r, status))
        return false;
    std::wstring error;
    if (OAuth478ParseTokenResponse(r.body, tokens, error)) return true;
    status = L"Token refresh failed (HTTP " + std::to_wstring(r.code) + L")" +
             (error.empty() ? L"" : L": " + error) +
             L" -- run :graphsearch auth again.";
    return false;
}
// Microsoft Graph search over driveItem (OneDrive + SharePoint libraries the
// signed-in user can see). queryString is KQL-ish, e.g. "report" or
// "report AND filetype:docx".
static bool Graph478Search(const std::wstring& accessToken,
                           const std::wstring& queryString, int size,
                           std::vector<Graph478Hit>& hits,
                           std::wstring& status) {
    Https478Result r;
    std::wstring headers = L"Authorization: Bearer " + accessToken +
                           L"\r\nContent-Type: application/json\r\n";
    if (!Https478Request(L"POST", L"https://graph.microsoft.com/v1.0/search/query",
                         headers, Graph478BuildSearchBody(queryString, 0, size),
                         16u * 1024 * 1024, r, status))
        return false;
    std::wstring error;
    if (r.code < 200 || r.code >= 300 ||
        !Graph478ParseSearchResponse(r.body, hits, error)) {
        status = L"Graph search failed (HTTP " + std::to_wstring(r.code) + L")" +
                 (error.empty() ? L"" : L": " + error) +
                 L" -- the app needs delegated Files.Read.All/Sites.Read.All; "
                 L"admin consent may be required by the tenant.";
        return false;
    }
    status = L"Graph: " + std::to_wstring(hits.size()) + L" hit(s)";
    return true;
}
// Download a hit's content (pre-authenticated @microsoft.graph.downloadUrl)
// into a grep sink, capped. No Authorization header: the URL is signed.
static bool Graph478GrepDownload(const std::wstring& downloadUrl,
                                 GrepSink& sink, ULONGLONG capBytes,
                                 std::wstring& status) {
    Https478Result r;
    if (!Https478Request(L"GET", downloadUrl, L"", "", 0, r, status, &sink,
                         capBytes))
        return false;
    if (r.code < 200 || r.code >= 300) {
        status = L"Graph download returned HTTP " + std::to_wstring(r.code);
        return false;
    }
    return true;
}

// ============================================================================
// Self-test (no live network): parsers, PDF, content index, JSON/token.
// ============================================================================
static bool SelfTest477Net(std::wstring& detail) {
    int checks = 0, fails = 0;
    std::wstring firstFail;
    auto check = [&](bool ok, const wchar_t* what) {
        ++checks;
        if (!ok) {
            ++fails;
            if (firstFail.empty()) firstFail = what;
        }
    };
    // --- FTP passive-mode parsers
    {
        std::string host; int port = 0;
        check(Ftp477ParsePasv("227 Entering Passive Mode (192,168,1,5,19,136).",
                              host, port) && host == "192.168.1.5" && port == 5000,
              L"PASV parse");
        check(!Ftp477ParsePasv("227 no parens here", host, port), L"PASV reject");
        check(Ftp477ParseEpsv("229 Entering Extended Passive Mode (|||6446|)", port) &&
                  port == 6446,
              L"EPSV parse");
        check(!Ftp477ParseEpsv("229 (||6446|)", port), L"EPSV reject");
    }
    // --- LIST parsing (Unix + DOS)
    {
        Ftp477Entry e;
        check(Ftp477ParseListLine(
                  L"-rw-r--r-- 1 owner group 1234 Jan  2  2024 report final.txt", e) &&
                  !e.isDir && e.size == 1234 && e.name == L"report final.txt" &&
                  e.mtime != 0,
              L"LIST unix file");
        check(Ftp477ParseListLine(
                  L"drwxr-xr-x 2 owner group 4096 Feb  3 15:04 My Folder", e) &&
                  e.isDir && e.name == L"My Folder" && e.mtime != 0,
              L"LIST unix dir");
        check(Ftp477ParseListLine(
                  L"lrwxrwxrwx 1 owner group 11 Mar  4  2023 linkname -> /target/path", e) &&
                  e.isLink && !e.isDir && e.name == L"linkname",
              L"LIST symlink");
        check(!Ftp477ParseListLine(L"total 42", e), L"LIST total skipped");
        check(Ftp477ParseListLine(L"01-02-24  03:04PM       <DIR>          Docs", e) &&
                  e.isDir && e.name == L"Docs" && e.mtime != 0,
              L"LIST DOS dir");
        check(Ftp477ParseListLine(L"12-31-99  11:59PM              54321 old file.bin", e) &&
                  !e.isDir && e.size == 54321 && e.name == L"old file.bin",
              L"LIST DOS file");
    }
    // --- MLSD parsing
    {
        Ftp477Entry e;
        check(Ftp477ParseMlsdLine(
                  L"type=file;size=987;modify=20240102150405; my file.txt", e) &&
                  !e.isDir && e.size == 987 && e.name == L"my file.txt" &&
                  e.mtime == Net477FileTimeFromCivil(2024, 1, 2, 15, 4, 5, true),
              L"MLSD file");
        check(Ftp477ParseMlsdLine(L"Type=dir;Modify=20231231235959; Sub Dir", e) &&
                  e.isDir && e.name == L"Sub Dir",
              L"MLSD dir (case-insensitive facts)");
        check(Ftp477ParseMlsdLine(L"type=cdir;modify=20240101000000; .", e) &&
                  e.isDir && e.name == L".",
              L"MLSD cdir");
    }
    // --- WebDAV: URL parse, PROPFIND fixture, HTTP date
    {
        bool https = false; std::wstring host, path; int port = 0;
        check(Dav477ParseUrl(L"https://example.com:8443/sites/team/Shared Documents",
                             https, host, port, path) && https &&
                  host == L"example.com" && port == 8443 &&
                  path == L"/sites/team/Shared Documents",
              L"DAV URL parse");
        check(Dav477ParseUrl(L"http://192.168.1.9/dav", https, host, port, path) &&
                  !https && port == 80,
              L"DAV URL default port");
        check(!Dav477ParseUrl(L"ftp://example.com/", https, host, port, path),
              L"DAV URL rejects ftp");
        check(Net477Base64("user:pass") == "dXNlcjpwYXNz", L"base64");
        check(Dav477ParseHttpDate(L"Mon, 02 Jan 2024 15:04:05 GMT") ==
                  Net477FileTimeFromCivil(2024, 1, 2, 15, 4, 5, true),
              L"HTTP date parse");
        const char* xml =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<D:multistatus xmlns:D=\"DAV:\">"
            "<D:response><D:href>/dav/</D:href><D:propstat><D:prop>"
            "<D:displayname>dav</D:displayname>"
            "<D:resourcetype><D:collection/></D:resourcetype>"
            "</D:prop><D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>"
            "<D:response><D:href>/dav/report%20final.txt</D:href><D:propstat><D:prop>"
            "<D:displayname>report final.txt</D:displayname>"
            "<D:getcontentlength>12345</D:getcontentlength>"
            "<D:getlastmodified>Mon, 02 Jan 2024 15:04:05 GMT</D:getlastmodified>"
            "<D:resourcetype/>"
            "</D:prop><D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>"
            "<D:response><D:href>/dav/Sub%20Dir/</D:href><D:propstat><D:prop>"
            "<D:displayname>Sub &amp; Dir</D:displayname>"
            "<D:resourcetype><D:collection/></D:resourcetype>"
            "</D:prop><D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>"
            "</D:multistatus>";
        std::vector<Dav477Entry> entries;
        check(Dav477ParsePropfind(xml, entries) && entries.size() == 3,
              L"PROPFIND fixture count");
        if (entries.size() == 3) {
            check(entries[0].isDir && entries[0].hrefPath == L"/dav/",
                  L"PROPFIND self collection");
            check(!entries[1].isDir && entries[1].size == 12345 &&
                      entries[1].name == L"report final.txt" &&
                      entries[1].hrefPath == L"/dav/report final.txt" &&
                      entries[1].mtime ==
                          Net477FileTimeFromCivil(2024, 1, 2, 15, 4, 5, true),
                  L"PROPFIND file entry");
            check(entries[2].isDir && entries[2].name == L"Sub & Dir",
                  L"PROPFIND entity + collection");
        }
    }
    // --- PDF export
    {
        std::vector<UltraRow> rows;
        UltraRow r;
        r.name = L"NeedleReport477 (final).pdf";
        r.dir = L"C:\\Docs\\Reports";
        r.fullPath = r.dir + L"\\" + r.name;
        r.size = 123456;
        r.mtime = Net477FileTimeFromCivil(2024, 1, 2, 15, 4, 5, true);
        r.statLoaded = true;
        rows.push_back(r);
        UltraRow d;
        d.name = L"Folder477";
        d.dir = L"C:\\Docs";
        d.isDir = true;
        rows.push_back(d);
        std::string pdf = PdfExp477Build(rows);
        check(pdf.rfind("%PDF-1.4", 0) == 0, L"PDF header");
        check(pdf.find("NeedleReport477 \\(final\\).pdf") != std::string::npos,
              L"PDF needle row text (escaped)");
        check(pdf.find("Folder477") != std::string::npos &&
                  pdf.find("<DIR>") != std::string::npos,
              L"PDF dir row");
        // xref sanity: startxref points at "xref", first object offset at "1 0 obj".
        size_t sx = pdf.rfind("startxref");
        check(sx != std::string::npos, L"PDF startxref present");
        if (sx != std::string::npos) {
            long xrefOff = atol(pdf.c_str() + sx + 9);
            check(xrefOff > 0 && (size_t)xrefOff < pdf.size() &&
                      pdf.compare((size_t)xrefOff, 4, "xref") == 0,
                  L"PDF xref offset");
            size_t line2 = pdf.find('\n', (size_t)xrefOff);
            size_t freeEntry = pdf.find('\n', line2 + 1);
            long obj1 = atol(pdf.c_str() + freeEntry + 1 + 20);
            check(obj1 > 0 && (size_t)obj1 < pdf.size() &&
                      pdf.compare((size_t)obj1, 7, "1 0 obj") == 0,
                  L"PDF object offset");
        }
        check(pdf.find("%%EOF") != std::string::npos, L"PDF EOF");
        std::string empty = PdfExp477Build(std::vector<UltraRow>());
        check(empty.find("No results") != std::string::npos, L"PDF empty");
    }
    // --- Content index on a temp dir
    {
        wchar_t tmp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, tmp);
        std::wstring dir = std::wstring(tmp) + L"sd477-ci-" +
                           std::to_wstring(GetCurrentProcessId()) + L"-" +
                           std::to_wstring(GetTickCount64());
        Ci477Index idx;
        check(idx.Open(dir), L"CI open");
        check(idx.AddOrUpdate(L"C:\\Docs\\alpha.txt", 111, 100,
                              L"The quick brown fox jumps over the lazy dog. "
                              L"Quick brown foxes are quick."),
              L"CI add alpha");
        check(idx.AddOrUpdate(L"C:\\Docs\\beta.txt", 222, 200,
                              L"A slow green turtle naps. The fox sleeps too."),
              L"CI add beta");
        Ci477QueryOpts qo;
        std::vector<UltraRow> hits;
        check(idx.Query(L"fox", qo, hits) && hits.size() == 2, L"CI term query");
        check(idx.Query(L"\"quick brown fox\"", qo, hits) && hits.size() == 1 &&
                  hits[0].name == L"alpha.txt" && !hits[0].snippet.empty(),
              L"CI phrase query");
        check(idx.Query(L"\"brown quick\"", qo, hits) && hits.empty(),
              L"CI phrase order matters");
        check(idx.Query(L"fox turtle", qo, hits) && hits.size() == 1 &&
                  hits[0].name == L"beta.txt",
              L"CI AND query");
        Ci477QueryOpts qoOr;
        qoOr.requireAllTerms = false;
        check(idx.Query(L"turtle zebra", qoOr, hits) && hits.size() == 1,
              L"CI OR query");
        check(idx.NeedsUpdate(L"C:\\Docs\\alpha.txt", 999, 100) &&
                  !idx.NeedsUpdate(L"C:\\Docs\\alpha.txt", 111, 100),
              L"CI needs-update check");
        // Update replaces old postings.
        check(idx.AddOrUpdate(L"C:\\Docs\\alpha.txt", 333, 101,
                              L"Completely different zebra content now."),
              L"CI update alpha");
        check(idx.Query(L"\"quick brown\"", qo, hits) && hits.empty(),
              L"CI update drops old terms");
        check(idx.Query(L"zebra", qo, hits) && hits.size() == 1, L"CI updated term");
        // Invalidate + persistence round trip.
        check(idx.Remove(L"C:\\Docs\\beta.txt"), L"CI remove beta");
        check(idx.Query(L"turtle", qo, hits) && hits.empty(), L"CI removed doc gone");
        Ci477Stats st = idx.Stats();
        check(st.docs == 1 && st.tombstones == 1 && st.terms > 0, L"CI stats");
        check(idx.Save(), L"CI save");
        Ci477Index idx2;
        check(idx2.Open(dir), L"CI reopen");
        check(idx2.Query(L"zebra", qo, hits) && hits.size() == 1 &&
                  hits[0].fullPath == L"C:\\Docs\\alpha.txt",
              L"CI persisted query");
        check(idx2.Query(L"turtle", qo, hits) && hits.empty(),
              L"CI tombstone persisted");
        DeleteFileW((dir + L"\\content-index-477.bin").c_str());
        RemoveDirectoryW(dir.c_str());
    }
    // --- Central index JSON + token + target parsing
    {
        std::vector<UltraRow> rows;
        UltraRow r;
        r.name = L"quo\"te\\back.txt";
        r.dir = L"C:\\My Docs";
        r.fullPath = L"C:\\My Docs\\quo\"te\\back.txt";
        r.ext = L".txt";
        r.size = 424242;
        r.mtime = 133500000000000000ULL;
        r.snippet = L"line one\nline two \x05e9\x05dc\x05d5\x05dd";   // + Hebrew
        r.matchLine = 7;
        r.matchWhere = L"MFT";
        rows.push_back(r);
        UltraRow d;
        d.name = L"Dir477";
        d.isDir = true;
        rows.push_back(d);
        std::string json = Idx477RowsToJson(rows);
        std::vector<UltraRow> back;
        check(Idx477RowsFromJson(json, back) && back.size() == 2, L"JSON round trip count");
        if (back.size() == 2) {
            check(back[0].name == r.name && back[0].dir == r.dir &&
                      back[0].fullPath == r.fullPath && back[0].size == r.size &&
                      back[0].mtime == r.mtime && back[0].snippet == r.snippet &&
                      back[0].matchLine == 7 && !back[0].isDir && back[1].isDir,
                  L"JSON round trip fields");
        }
        check(!Idx477RowsFromJson("{not json", back), L"JSON reject garbage");
        check(Idx477TokenOk("s3cret-token", "s3cret-token"), L"token match");
        check(!Idx477TokenOk("s3cret-toke", "s3cret-token"), L"token prefix rejected");
        check(!Idx477TokenOk("s3cret-tokenX", "s3cret-token"), L"token suffix rejected");
        check(!Idx477TokenOk("", ""), L"empty token never ok");
        std::wstring q;
        std::string tok;
        check(Idx477ParseSearchTarget("/index/search?q=hello%20world&token=abc%2B123",
                                      q, tok) &&
                  q == L"hello world" && tok == "abc+123",
              L"search target parse");
        check(!Idx477ParseSearchTarget("/other?q=x", q, tok), L"search target reject");
        check(Net477IsPrivateIp("192.168.1.5") && Net477IsPrivateIp("10.0.0.9") &&
                  Net477IsPrivateIp("172.16.3.4") && Net477IsPrivateIp("127.0.0.1") &&
                  !Net477IsPrivateIp("8.8.8.8") && !Net477IsPrivateIp("172.32.0.1") &&
                  !Net477IsPrivateIp("not-an-ip"),
              L"private IP check");
    }
    // --- 4.78.0: stemming / prefix / fuzzy / compaction / size cap
    {
        check(Ci478Stem(L"running") == L"run" &&
                  Ci478Stem(L"runs") == Ci478Stem(L"run") &&
                  Ci478Stem(L"ponies") == L"poni" &&
                  Ci478Stem(L"stopped") == L"stop" &&
                  Ci478Stem(L"quickly") == L"quick",
              L"478 stemming-lite");
        check(Ci478EditDistanceLE(L"kitten", L"sitting", 3) == 3 &&
                  Ci478EditDistanceLE(L"kitten", L"sitting", 2) == 3 &&
                  Ci478EditDistanceLE(L"fox", L"fix", 1) == 1,
              L"478 bounded edit distance");
        wchar_t tmp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, tmp);
        std::wstring dir = std::wstring(tmp) + L"sd478-ci-" +
                           std::to_wstring(GetCurrentProcessId()) + L"-" +
                           std::to_wstring(GetTickCount64());
        Ci477Index idx;
        check(idx.Open(dir), L"478 CI open");
        idx.AddOrUpdate(L"C:\\Docs\\run.txt", 1, 10,
                        L"Running runners run daily. The receiver receives.");
        idx.AddOrUpdate(L"C:\\Docs\\walk.txt", 2, 10,
                        L"Walking walkers walk slowly.");
        Ci477QueryOpts qo;
        std::vector<UltraRow> hits;
        check(idx.Query(L"run", qo, hits) && hits.size() == 1 &&
                  hits[0].name == L"run.txt",
              L"478 stem query matches running/runners");
        check(idx.Query(L"walk*", qo, hits) && hits.size() == 1 &&
                  hits[0].name == L"walk.txt",
              L"478 prefix query");
        check(idx.Query(L"~recieve", qo, hits) && hits.size() == 1 &&
                  hits[0].name == L"run.txt",
              L"478 fuzzy query (transposed letters)");
        check(idx.Query(L"~1walk", qo, hits) && hits.size() == 1,
              L"478 fuzzy explicit bound");
        check(idx.Query(L"~zzzzz", qo, hits) && hits.empty(),
              L"478 fuzzy no match");
        // Compaction drops tombstones and keeps queries working.
        idx.AddOrUpdate(L"C:\\Docs\\gone.txt", 3, 10, L"ephemeral zebra");
        idx.Remove(L"C:\\Docs\\gone.txt");
        check(idx.Stats().tombstones == 1, L"478 tombstone before compact");
        check(idx.Compact() == 1 && idx.Stats().tombstones == 0 &&
                  idx.Stats().docs == 2,
              L"478 compaction");
        check(idx.Query(L"running", qo, hits) && hits.size() == 1,
              L"478 query after compaction");
        check(idx.Stats().diskBytes > 0 && idx.Stats().approxBytes > 0,
              L"478 stats bytes");
        // Size cap refuses new docs, allows updates.
        idx.SetSizeCapBytes(1);
        check(!idx.AddOrUpdate(L"C:\\Docs\\new.txt", 4, 10, L"brand new doc"),
              L"478 size cap refuses new doc");
        check(idx.AddOrUpdate(L"C:\\Docs\\run.txt", 5, 10,
                              L"Running again today."),
              L"478 size cap allows update");
        idx.SetSizeCapBytes(0);
        // Prefix removal (folder delete).
        idx.AddOrUpdate(L"C:\\Docs\\Sub\\deep.txt", 6, 10, L"deep zebra");
        check(idx.RemoveUnderPrefix(L"C:\\Docs\\Sub") == 1 &&
                  idx.Query(L"zebra", qo, hits) && hits.empty(),
              L"478 remove under prefix");
        std::vector<std::wstring> alive;
        idx.AlivePathsUnder(L"C:\\Docs", alive);
        check(alive.size() == 2, L"478 alive paths under root");
        DeleteFileW((dir + L"\\content-index-477.bin").c_str());
        RemoveDirectoryW(dir.c_str());
    }
    // --- 4.78.0: DASL / Graph / device-code / token parsers
    {
        std::string dasl = Dav478BuildDaslBody(L"/sites/team", L"a&b<c>");
        check(dasl.find("basicsearch") != std::string::npos &&
                  dasl.find("a&amp;b&lt;c&gt;") != std::string::npos &&
                  dasl.find("<D:href>/sites/team</D:href>") != std::string::npos,
              L"478 DASL body + escaping");
        const char* daslXml =
            "<D:multistatus xmlns:D=\"DAV:\">"
            "<D:response><D:href>/sites/team/Report%20Q1.docx</D:href>"
            "<D:propstat><D:prop><D:displayname>Report Q1.docx</D:displayname>"
            "<D:getcontentlength>777</D:getcontentlength>"
            "<D:resourcetype/></D:prop>"
            "<D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>"
            "</D:multistatus>";
        std::vector<Dav477Entry> entries;
        check(Dav477ParsePropfind(daslXml, entries) && entries.size() == 1 &&
                  entries[0].name == L"Report Q1.docx" && entries[0].size == 777,
              L"478 DASL 207 response parses");
        OAuth478DeviceCode dc;
        std::wstring err;
        check(OAuth478ParseDeviceCode(
                  "{\"device_code\":\"DC1\",\"user_code\":\"ABCD-EFGH\","
                  "\"verification_uri\":\"https://microsoft.com/devicelogin\","
                  "\"expires_in\":900,\"interval\":5}", dc, err) &&
                  dc.userCode == L"ABCD-EFGH" && dc.intervalSec == 5,
              L"478 device-code parse");
        check(!OAuth478ParseDeviceCode(
                  "{\"error\":\"invalid_client\",\"error_description\":\"bad id\"}",
                  dc, err) && err == L"bad id",
              L"478 device-code error parse");
        OAuth478Tokens tk;
        check(!OAuth478ParseTokenResponse("{\"error\":\"authorization_pending\"}",
                                          tk, err) && tk.pending,
              L"478 token pending");
        check(!OAuth478ParseTokenResponse("{\"error\":\"slow_down\"}", tk, err) &&
                  tk.slowDown,
              L"478 token slow_down");
        check(OAuth478ParseTokenResponse(
                  "{\"access_token\":\"AT\",\"refresh_token\":\"RT\","
                  "\"expires_in\":3599}", tk, err) &&
                  tk.accessToken == L"AT" && tk.refreshToken == L"RT",
              L"478 token parse");
        std::vector<Graph478Hit> ghits;
        const char* gj =
            "{\"value\":[{\"hitsContainers\":[{\"hits\":["
            "{\"summary\":\"s\",\"resource\":{\"id\":\"01A\","
            "\"name\":\"Report.docx\",\"webUrl\":\"https://x/Report.docx\","
            "\"size\":12345,\"lastModifiedDateTime\":\"2026-12-01T10:00:00Z\","
            "\"@microsoft.graph.downloadUrl\":\"https://dl/x?tempauth=abc\","
            "\"file\":{},\"parentReference\":{\"driveId\":\"d1\","
            "\"path\":\"/drive/root:/Docs\"}}},"
            "{\"resource\":{\"id\":\"02B\",\"name\":\"Folder\","
            "\"webUrl\":\"https://x/Folder\",\"folder\":{}}}]}]}]}";
        check(Graph478ParseSearchResponse(gj, ghits, err) && ghits.size() == 2 &&
                  ghits[0].name == L"Report.docx" && ghits[0].size == 12345 &&
                  ghits[0].downloadUrl.find(L"tempauth") != std::wstring::npos &&
                  ghits[1].isDir,
              L"478 Graph search response parse");
        check(!Graph478ParseSearchResponse(
                  "{\"error\":{\"code\":\"BadRequest\",\"message\":\"nope\"}}",
                  ghits, err) && err == L"nope",
              L"478 Graph error parse");
        check(Graph478BuildSearchBody(L"a \"b\"", 0, 25)
                      .find("driveItem") != std::string::npos,
              L"478 Graph request body");
    }
    // --- 4.78.0: remotes / merge dedupe / stale cache / rotate / admin
    {
        std::vector<Idx478Remote> rs;
        Idx478Remote r;
        r.host = L"192.168.1.5"; r.port = 8977; r.tls = true;
        r.enabled = false; r.pin = L"AA:BB"; r.token = L"tok|en";
        rs.push_back(r);
        std::vector<Idx478Remote> back =
            Idx478RemotesParse(Idx478RemotesSerialize(rs));
        check(back.size() == 1 && back[0].host == L"192.168.1.5" &&
                  back[0].port == 8977 && back[0].tls && !back[0].enabled &&
                  back[0].token == L"tok|en",
              L"478 remotes round trip");
        std::vector<std::wstring> into = { L"a", L"b" };
        std::vector<std::wstring> extra = { L"b", L"c", L"c" };
        check(Idx478MergeDedupe(into, extra,
                                [](const std::wstring& s) { return s; }) == 1 &&
                  into.size() == 3,
              L"478 multi-host merge dedupe");
        long long ts = 0;
        std::wstring host;
        std::string json;
        check(Idx478CacheUnframe(
                  Idx478CacheFrame(1766000000, L"pc1", "{\"ok\":true}"), ts,
                  host, json) && ts == 1766000000 && host == L"pc1",
              L"478 stale cache framing");
        check(Idx478StaleLabel(L"pc1", L"2026-12-20", 7200)
                      .find(L"2h old") != std::wstring::npos,
              L"478 stale label");
        unsigned char bytes[4] = { 0xde, 0xad, 0xbe, 0xef };
        check(Idx478TokenFromBytes(bytes, 4) == L"deadbeef" &&
                  Idx478TokenLooksValid(L"abcdefghijkl") &&
                  !Idx478TokenLooksValid(L"short"),
              L"478 token rotate formatting/validation");
        check(Idx478FingerprintEq(L"AA:BB:cc", L"aabbcc") &&
                  !Idx478FingerprintEq(L"", L"aa"),
              L"478 fingerprint pin compare");
        std::string path;
        std::wstring q;
        std::string tok;
        bool content = false;
        check(Idx478ParseTarget("/index/search?q=hi&token=t&content=1", path, q,
                                tok, content) &&
                  path == "/index/search" && content && q == L"hi",
              L"478 content target parse");
        check(Idx478ParseTarget("/admin?token=t", path, q, tok, content) &&
                  path == "/admin" && !content,
              L"478 admin target parse");
        check(!Idx478ParseTarget("/etc/passwd?token=t", path, q, tok, content),
              L"478 target reject");
        check(Idx478FormToken("x=1&token=a%20b") == "a b",
              L"478 rotate form token");
        std::vector<Idx478ClientSeen> clients;
        Idx478ClientSeen c;
        c.ip = L"10.0.0.2<script>"; c.queries = 3; c.lastKind = L"name";
        clients.push_back(c);
        std::string html = Idx478AdminHtml(L"PC<1>", 8975, true, true,
                                           L"AA:BB", clients, L"tok\"en");
        check(html.find("<script>") == std::string::npos &&
                  html.find("/admin/rotate") != std::string::npos,
              L"478 admin page escaping");
        Ci478ExtOpts eo;
        check(Ci478ClassifyExt(L".pdf", eo) == Ci478ExtDoc &&
                  Ci478ClassifyExt(L".zip", eo) == Ci478ExtNone,
              L"478 ext classification defaults");
        eo.archives = true;
        check(Ci478ClassifyExt(L".zip", eo) == Ci478ExtArchive,
              L"478 ext classification archives opt-in");
        std::vector<Ci478WatchEvent> ev = {
            { 1, L"C:\\a.txt" }, { 2, L"c:\\A.txt" }, { 2, L"C:\\b.txt" },
            { 1, L"C:\\b.txt" }, { 3, L"C:\\c.txt" }, { 3, L"C:\\c.txt" } };
        std::vector<Ci478WatchEvent> co = Ci478CoalesceWatch(ev);
        check(co.size() == 2 && co[0].action == 3,
              L"478 watcher coalesce");
    }
    detail = L"477net: " + std::to_wstring(checks - fails) + L"/" +
             std::to_wstring(checks) + L" checks passed";
    if (fails) detail += L"; first failure: " + firstFail;
    return fails == 0;
}
