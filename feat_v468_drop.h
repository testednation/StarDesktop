#pragma once
// ---- 4.68.0 Category 5 & NekoDrop Suite:
//      LocalSend v2 LAN Discovery & File Transfer, AirDrop/NekoDrop Visual Radar (:drop / :radar),
//      LAN QR File Share & Web Drop (:share), Cross-Protocol Auto-Relay (:relay),
//      TCP Port Monitor (:portcheck & %port:host:port%), Widgets 2.0 (Sparklines + Interactive Checklist)

// Forward decls to main.cpp widget helpers defined later
static bool CwWrite(const std::wstring& path, const std::wstring& body);
static std::wstring CwDir();

static std::wstring DropGetLanIp() {
    ULONG sz = 16384; std::vector<BYTE> buf(sz);
    IP_ADAPTER_ADDRESSES* a = (IP_ADAPTER_ADDRESSES*)buf.data();
    const ULONG fl = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG r = GetAdaptersAddresses(AF_INET, fl, nullptr, a, &sz);
    if (r == ERROR_BUFFER_OVERFLOW) { buf.resize(sz); a = (IP_ADAPTER_ADDRESSES*)buf.data(); r = GetAdaptersAddresses(AF_INET, fl, nullptr, a, &sz); }
    if (r == NO_ERROR) {
        for (; a; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
            for (IP_ADAPTER_UNICAST_ADDRESS* u = a->FirstUnicastAddress; u; u = u->Next) {
                if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET) continue;
                char s[64] = {};
                inet_ntop(AF_INET, &((sockaddr_in*)u->Address.lpSockaddr)->sin_addr, s, sizeof(s));
                if (strncmp(s, "169.254.", 8) != 0 && strcmp(s, "127.0.0.1") != 0) return StFromUtf8(s);
            }
        }
    }
    return L"127.0.0.1";
}

// ============================================================================
// 5.1 TCP Port / Endpoint Monitor (:portcheck host:port & %port:host:port%)
// ============================================================================
struct PortCheckResult { bool online = false; int rttMs = -1; std::wstring host; int port = 443; ULONGLONG checkedAt = 0; };
static std::map<std::wstring, PortCheckResult> g_portCache;
static CRITICAL_SECTION g_portCs;
static volatile LONG g_portCsInit = 0;

static bool TcpPortProbe(const std::wstring& host, int port, int timeoutMs, int& rttMs) {
    rttMs = -1;
    if (host.empty() || port <= 0 || port > 65535) return false;
    WSADATA wd = {};
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) return false;
    std::string h8 = StToUtf8(host);
    char pstr[16]; snprintf(pstr, sizeof(pstr), "%d", port);
    addrinfo hints = {}, *res = nullptr;
    hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM; hints.ai_protocol = IPPROTO_TCP;
    bool ok = false;
    if (getaddrinfo(h8.c_str(), pstr, &hints, &res) == 0 && res) {
        SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (s != INVALID_SOCKET) {
            u_long nb = 1; ioctlsocket(s, FIONBIO, &nb);
            ULONGLONG t0 = GetTickCount64();
            int rc = connect(s, res->ai_addr, (int)res->ai_addrlen);
            if (rc == 0) {
                ok = true; rttMs = (int)(GetTickCount64() - t0);
            } else if (WSAGetLastError() == WSAEWOULDBLOCK) {
                fd_set wf, ef; FD_ZERO(&wf); FD_ZERO(&ef); FD_SET(s, &wf); FD_SET(s, &ef);
                timeval tv = { timeoutMs / 1000, (timeoutMs % 1000) * 1000 };
                if (select(0, nullptr, &wf, &ef, &tv) > 0 && FD_ISSET(s, &wf)) {
                    int soErr = 0; int len = sizeof(soErr);
                    if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&soErr, &len) == 0 && soErr == 0) {
                        ok = true; rttMs = (int)(GetTickCount64() - t0);
                    }
                }
            }
            closesocket(s);
        }
        freeaddrinfo(res);
    }
    WSACleanup();
    return ok;
}

static bool ParseHostPort(const std::wstring& spec, std::wstring& host, int& port) {
    std::wstring s = Trim(spec);
    size_t col = s.rfind(L':');
    if (col == std::wstring::npos) { host = s; port = 443; return !host.empty(); }
    host = Trim(s.substr(0, col));
    port = _wtoi(s.substr(col + 1).c_str());
    return !host.empty() && port > 0 && port <= 65535;
}

static DWORD WINAPI PortProbeThread(LPVOID lp) {
    std::wstring* key = (std::wstring*)lp;
    std::wstring host; int port = 443;
    if (key && ParseHostPort(*key, host, port)) {
        int rtt = -1;
        bool ok = TcpPortProbe(host, port, 1500, rtt);
        EnsureCsOnce(&g_portCsInit, &g_portCs);
        EnterCriticalSection(&g_portCs);
        g_portCache[*key] = { ok, rtt, host, port, GetTickCount64() };
        LeaveCriticalSection(&g_portCs);
    }
    delete key;
    return 0;
}

static std::wstring PortTokenValue(const std::wstring& spec) {
    EnsureCsOnce(&g_portCsInit, &g_portCs);
    std::wstring key = Lower(Trim(spec));
    ULONGLONG now = GetTickCount64();
    bool needProbe = false;
    PortCheckResult cur = {};
    EnterCriticalSection(&g_portCs);
    auto it = g_portCache.find(key);
    if (it == g_portCache.end()) {
        g_portCache[key] = { false, -1, L"", 0, now };
        needProbe = true;
    } else {
        cur = it->second;
        if (now - cur.checkedAt > 30000ULL) { it->second.checkedAt = now; needProbe = true; }
    }
    LeaveCriticalSection(&g_portCs);
    if (needProbe) {
        HANDLE th = CreateThread(nullptr, 0, PortProbeThread, new std::wstring(key), 0, nullptr);
        if (th) CloseHandle(th);
    }
    if (cur.host.empty()) return L"Checking " + spec + L"...";
    return cur.online ? (L"\u25CF " + std::to_wstring(cur.rttMs) + L" ms") : L"\u25CB Offline";
}

// ============================================================================
// 5.2 Widgets 2.0: Live Sparkline History Buffers & Renderer
// ============================================================================
static const int SPARK_N = 32;
static float g_sparkCpu[SPARK_N] = {};
static float g_sparkRam[SPARK_N] = {};
static float g_sparkNet[SPARK_N] = {};
static int g_sparkHead = 0;

static void SparklinePush(float cpuPct, float ramPct, float netKbps) {
    g_sparkCpu[g_sparkHead] = imax(0.f, imin(100.f, cpuPct));
    g_sparkRam[g_sparkHead] = imax(0.f, imin(100.f, ramPct));
    g_sparkNet[g_sparkHead] = imax(0.f, netKbps);
    g_sparkHead = (g_sparkHead + 1) % SPARK_N;
}

static void CwDrawSparkline(Graphics& g, const float* ring, float maxVal, int x, int y, int w, int h, COLORREF col) {
    if (w < 20 || h < 12) return;
    float hi = maxVal;
    if (hi <= 0.f) {
        hi = 10.f;
        for (int i = 0; i < SPARK_N; ++i) if (ring[i] > hi) hi = ring[i];
    }
    std::vector<PointF> pts; pts.reserve(SPARK_N + 2);
    for (int i = 0; i < SPARK_N; ++i) {
        int idx = (g_sparkHead + i) % SPARK_N;
        float v = ring[idx] / hi; if (v > 1.f) v = 1.f; if (v < 0.f) v = 0.f;
        REAL px = (REAL)x + (REAL)i * (REAL)w / (REAL)(SPARK_N - 1);
        REAL py = (REAL)(y + h) - v * (REAL)(h - 2) - 1.f;
        pts.push_back(PointF(px, py));
    }
    GraphicsPath area;
    area.AddLine(PointF((REAL)x, (REAL)(y + h)), pts.front());
    area.AddLines(pts.data(), (INT)pts.size());
    area.AddLine(pts.back(), PointF((REAL)(x + w), (REAL)(y + h)));
    area.CloseFigure();
    SolidBrush fb(Color(55, GetRValue(col), GetGValue(col), GetBValue(col)));
    g.FillPath(&fb, &area);
    Pen lp(Color(235, GetRValue(col), GetGValue(col), GetBValue(col)), 1.8f);
    g.DrawLines(&lp, pts.data(), (INT)pts.size());
}

// ============================================================================
// 5.3 Cross-Protocol Auto-Relay Rules (:relay)
// ============================================================================
struct DropRelayRule { std::wstring sourceMatch, targetKind /* folder|peer */, targetVal; };
static std::vector<DropRelayRule> g_relayRules;
static bool g_relayLoaded = false;

static std::wstring RelayPath() {
    wchar_t la[MAX_PATH] = {};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH)) return L"";
    std::wstring d = std::wstring(la) + L"\\StarDesktop";
    CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\relay.txt";
}

static void RelaySave() {
    std::wstring p = RelayPath(); if (p.empty()) return;
    std::string out;
    for (const auto& r : g_relayRules) out += StToUtf8(r.sourceMatch) + "\t" + StToUtf8(r.targetKind) + "\t" + StToUtf8(r.targetVal) + "\n";
    HANDLE f = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) { DWORD bw = 0; WriteFile(f, out.data(), (DWORD)out.size(), &bw, nullptr); CloseHandle(f); }
}

static void RelayLoad() {
    if (g_relayLoaded) return;
    g_relayLoaded = true;
    g_relayRules.clear();
    std::wstring p = RelayPath();
    HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD sz = GetFileSize(f, nullptr);
    if (sz > 0 && sz < 131072) {
        std::string buf(sz, '\0'); DWORD rd = 0;
        if (ReadFile(f, &buf[0], sz, &rd, nullptr)) {
            size_t pos = 0;
            while (pos < rd) {
                size_t nl = buf.find('\n', pos);
                std::string ln = (nl == std::string::npos) ? buf.substr(pos, rd - pos) : buf.substr(pos, nl - pos);
                if (!ln.empty() && ln.back() == '\r') ln.pop_back();
                size_t t1 = ln.find('\t'), t2 = (t1 == std::string::npos) ? std::string::npos : ln.find('\t', t1 + 1);
                if (t1 != std::string::npos && t2 != std::string::npos) {
                    g_relayRules.push_back({ Trim(StFromUtf8(ln.substr(0, t1))), Trim(StFromUtf8(ln.substr(t1 + 1, t2 - t1 - 1))), Trim(StFromUtf8(ln.substr(t2 + 1))) });
                }
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
        }
    }
    CloseHandle(f);
}

static bool RelayAddRule(const std::wstring& src, const std::wstring& kind, const std::wstring& val) {
    RelayLoad();
    if (Trim(src).empty() || Trim(val).empty()) return false;
    g_relayRules.push_back({ Trim(src), Lower(Trim(kind)), Trim(val) });
    RelaySave();
    return true;
}

// ============================================================================
// 5.4 LAN QR File Share & Web Drop HTTP Server (:share, port 8974)
// ============================================================================
static volatile LONG g_shareRunning = 0;
static std::wstring g_shareFilePath;
static std::wstring g_shareToken;
static std::wstring g_shareHostIp;
static CRITICAL_SECTION g_shareCs;
static volatile LONG g_shareCsInit = 0;

static std::wstring DropDownloadsDir() {
    std::wstring d = HomeDirW() + L"\\Downloads\\StarDrop";
    CreateDirectoryW((HomeDirW() + L"\\Downloads").c_str(), nullptr);
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}

static std::wstring DropGenToken() {
    uint64_t v = GetTickCount64() ^ ((uint64_t)GetCurrentProcessId() << 24) ^ ((uint64_t)GetCurrentThreadId() << 8);
    v = (v ^ (v >> 30)) * 0xbf58476d1ce4e5b9ULL;
    wchar_t b[20]; swprintf_s(b, L"%08x", (unsigned)(v & 0xFFFFFFFFu));
    return b;
}

static std::wstring SanitizeFileLeaf(const std::wstring& s) {
    std::wstring out;
    for (wchar_t c : s) {
        if (c == L'\\' || c == L'/' || c == L':' || c == L'*' || c == L'?' || c == L'"' || c == L'<' || c == L'>' || c == L'|' || c < 32)
            out.push_back(L'_');
        else out.push_back(c);
    }
    out = Trim(out);
    if (out.empty() || out == L"." || out == L"..") out = L"file_" + std::to_wstring(GetTickCount64() % 100000) + L".bin";
    return out;
}

static std::string JsonGetStr(const std::string& js, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t p = js.find(pat);
    if (p == std::string::npos) return "";
    size_t col = js.find(':', p + pat.size());
    if (col == std::string::npos) return "";
    size_t q1 = js.find('"', col + 1);
    if (q1 == std::string::npos) return "";
    std::string out;
    for (size_t i = q1 + 1; i < js.size(); ++i) {
        if (js[i] == '\\' && i + 1 < js.size()) { out.push_back(js[++i]); continue; }
        if (js[i] == '"') break;
        out.push_back(js[i]);
    }
    return out;
}

static int JsonGetInt(const std::string& js, const std::string& key, int defVal = 0) {
    std::string pat = "\"" + key + "\"";
    size_t p = js.find(pat);
    if (p == std::string::npos) return defVal;
    size_t col = js.find(':', p + pat.size());
    if (col == std::string::npos) return defVal;
    ++col;
    while (col < js.size() && (js[col] == ' ' || js[col] == '\t')) ++col;
    return atoi(js.c_str() + col);
}

static std::string JsonEsc(const std::string& s) {
    std::string o; o.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back(c); }
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else if ((unsigned char)c >= 32) o.push_back(c);
    }
    return o;
}

// Forward decl for peer send used by relay
static void DropRelayOnReceive(const std::wstring& sender, const std::wstring& savedFile);
static void AirBridgeFlyoutShow();

static DWORD WINAPI ShareServerThread(LPVOID) {
    WSADATA wd = {};
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) { InterlockedExchange(&g_shareRunning, 0); return 0; }
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) { WSACleanup(); InterlockedExchange(&g_shareRunning, 0); return 0; }
    int opt = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
    sockaddr_in addr = {}; addr.sin_family = AF_INET; addr.sin_addr.s_addr = INADDR_ANY; addr.sin_port = htons(8974);
    if (bind(s, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR || listen(s, 8) == SOCKET_ERROR) {
        closesocket(s); WSACleanup(); InterlockedExchange(&g_shareRunning, 0); return 0;
    }
    DWORD rto = 4000;
    while (InterlockedCompareExchange(&g_shareRunning, 1, 1)) {
        fd_set rf; FD_ZERO(&rf); FD_SET(s, &rf);
        timeval tv = { 1, 0 };
        if (select(0, &rf, nullptr, nullptr, &tv) <= 0) continue;
        SOCKET cs = accept(s, nullptr, nullptr);
        if (cs == INVALID_SOCKET) continue;
        setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, (const char*)&rto, sizeof(rto));
        std::string head; head.reserve(4096);
        char buf[4096];
        size_t hdrEnd = std::string::npos;
        while (head.size() < 32768) {
            int r = recv(cs, buf, sizeof(buf), 0);
            if (r <= 0) break;
            head.append(buf, r);
            hdrEnd = head.find("\r\n\r\n");
            if (hdrEnd != std::string::npos) break;
        }
        if (hdrEnd != std::string::npos) {
            std::string firstLine = head.substr(0, head.find("\r\n"));
            std::string tok, fpath;
            EnterCriticalSection(&g_shareCs);
            tok = StToUtf8(g_shareToken);
            fpath = StToUtf8(g_shareFilePath);
            LeaveCriticalSection(&g_shareCs);
            if (firstLine.find("GET /d/" + tok) == 0 && !fpath.empty()) {
                std::wstring wf = StFromUtf8(fpath);
                HANDLE f = CreateFileW(wf.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (f != INVALID_HANDLE_VALUE) {
                    LARGE_INTEGER li = {}; GetFileSizeEx(f, &li);
                    std::string leaf = StToUtf8(FileNameOf(wf));
                    std::string hdr = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Disposition: attachment; filename=\"" + leaf + "\"\r\nContent-Length: " + std::to_string(li.QuadPart) + "\r\nConnection: close\r\n\r\n";
                    send(cs, hdr.data(), (int)hdr.size(), 0);
                    char fbuf[65536]; DWORD br = 0;
                    while (ReadFile(f, fbuf, sizeof(fbuf), &br, nullptr) && br > 0) {
                        if (send(cs, fbuf, (int)br, 0) <= 0) break;
                    }
                    CloseHandle(f);
                } else {
                    const char* nf = "HTTP/1.1 404 Not Found\r\nConnection: close\r\n\r\nFile not found";
                    send(cs, nf, (int)strlen(nf), 0);
                }
            } else if (firstLine.find("POST /upload/" + tok) == 0) {
                // Parse X-Filename header + Content-Length and stream body to Downloads\StarDrop
                size_t clPos = head.find("Content-Length:");
                if (clPos == std::string::npos) clPos = head.find("content-length:");
                long long cl = (clPos != std::string::npos) ? _atoi64(head.c_str() + clPos + 15) : 0;
                std::string fn = "drop.bin";
                size_t fnPos = head.find("X-Filename:");
                if (fnPos == std::string::npos) fnPos = head.find("x-filename:");
                if (fnPos != std::string::npos) {
                    size_t eol = head.find("\r\n", fnPos);
                    if (eol != std::string::npos) fn = head.substr(fnPos + 11, eol - fnPos - 11);
                }
                std::wstring leaf = SanitizeFileLeaf(StFromUtf8(UrlDecode(fn)));
                std::wstring dst = DropDownloadsDir() + L"\\" + leaf;
                HANDLE f = CreateFileW(dst.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (f != INVALID_HANDLE_VALUE) {
                    size_t bodyOff = hdrEnd + 4;
                    long long wrote = 0;
                    if (head.size() > bodyOff) {
                        DWORD w1 = 0; WriteFile(f, head.data() + bodyOff, (DWORD)(head.size() - bodyOff), &w1, nullptr);
                        wrote += w1;
                    }
                    char ubuf[32768];
                    while (wrote < cl) {
                        int r = recv(cs, ubuf, sizeof(ubuf), 0);
                        if (r <= 0) break;
                        DWORD bw = 0; WriteFile(f, ubuf, (DWORD)r, &bw, nullptr);
                        wrote += bw;
                    }
                    CloseHandle(f);
                    DropRelayOnReceive(L"WebDrop", dst);
                    const char* ok = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\n\r\n{\"ok\":true}";
                    send(cs, ok, (int)strlen(ok), 0);
                }
            } else if (firstLine.find("GET /u/" + tok) == 0 || firstLine.find("GET / ") == 0) {
                std::string leaf = fpath.empty() ? "" : StToUtf8(FileNameOf(StFromUtf8(fpath)));
                std::string html =
                    "<!DOCTYPE html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
                    "<title>StarDesktop Drop</title><style>"
                    "body{margin:0;padding:20px;background:#0d1117;color:#f0f6fc;font-family:-apple-system,Segoe UI,sans-serif;}"
                    ".c{max-width:440px;margin:0 auto;background:#161b22;border:1px solid #30363d;border-radius:16px;padding:20px;}"
                    "h2{margin:0 0 8px;color:#58a6ff;}p{color:#8b949e;font-size:14px;}"
                    ".b{display:block;width:100%;box-sizing:border-box;padding:13px;border-radius:12px;border:0;background:#238636;color:#fff;font-size:16px;font-weight:600;text-align:center;text-decoration:none;margin-top:12px;cursor:pointer;}"
                    "input,textarea{width:100%;box-sizing:border-box;background:#0d1117;color:#fff;border:1px solid #30363d;border-radius:10px;padding:10px;margin-top:10px;}"
                    "</style></head><body><div class='c'><h2>StarDesktop Drop</h2>";
                if (!leaf.empty()) {
                    html += "<p>Shared from PC: <b>" + leaf + "</b></p><a class='b' href='/d/" + tok + "'>Download " + leaf + "</a><hr style='border:0;border-top:1px solid #30363d;margin:18px 0;'>";
                }
                html += "<p>Send a file or text from your phone to this PC:</p>"
                        "<input type='file' id='f'><button class='b' style='background:#1f6feb' onclick='up()'>Send File to PC</button>"
                        "<textarea id='t' rows='3' placeholder='Or paste text / link to send to PC...'></textarea>"
                        "<button class='b' style='background:#8957e5' onclick='upTxt()'>Send Text to PC</button>"
                        "<p id='st'></p></div><script>"
                        "async function up(){const f=document.getElementById('f').files[0];if(!f)return;document.getElementById('st').innerText='Uploading '+f.name+'...';"
                        "const r=await fetch('/upload/" + tok + "',{method:'POST',headers:{'X-Filename':encodeURIComponent(f.name)},body:f});"
                        "document.getElementById('st').innerText=r.ok?'Sent to PC Downloads/StarDrop!':'Upload failed';}"
                        "async function upTxt(){const t=document.getElementById('t').value;if(!t)return;"
                        "const r=await fetch('/upload/" + tok + "',{method:'POST',headers:{'X-Filename':'note.txt'},body:t});"
                        "document.getElementById('st').innerText=r.ok?'Text sent to PC!':'Failed';}"
                        "</script></body></html>";
                std::string hdr = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " + std::to_string(html.size()) + "\r\nConnection: close\r\n\r\n";
                send(cs, hdr.data(), (int)hdr.size(), 0);
                send(cs, html.data(), (int)html.size(), 0);
            } else {
                const char* nf = "HTTP/1.1 403 Forbidden\r\nConnection: close\r\n\r\nInvalid share token";
                send(cs, nf, (int)strlen(nf), 0);
            }
        }
        closesocket(cs);
    }
    closesocket(s); WSACleanup();
    return 0;
}

static bool AirBridgeRunning();
static std::wstring AirBridgeShareFile(const std::wstring& filePath);
static std::wstring ShareStartFile(const std::wstring& filePath) {
    if (AirBridgeRunning()) return AirBridgeShareFile(filePath);   // 4.76.0: room vault takes over :8974
    EnsureCsOnce(&g_shareCsInit, &g_shareCs);
    std::wstring ip = DropGetLanIp();
    std::wstring tok = DropGenToken();
    EnterCriticalSection(&g_shareCs);
    g_shareFilePath = filePath;
    g_shareToken = tok;
    g_shareHostIp = ip;
    LeaveCriticalSection(&g_shareCs);
    if (InterlockedCompareExchange(&g_shareRunning, 1, 0) == 0) {
        HANDLE th = CreateThread(nullptr, 0, ShareServerThread, nullptr, 0, nullptr);
        if (th) CloseHandle(th);
    }
    std::wstring url = L"http://" + ip + L":8974/u/" + tok;
    ShowQrCard(filePath.empty() ? L"StarDesktop Web Drop" : (L"Share: " + FileNameOf(filePath)),
               L"Scan with iPhone / Android camera on Wi-Fi", url);
    return url;
}

// ============================================================================
// 5.5 LocalSend v2 Protocol Engine (UDP Multicast 224.0.0.167:53317 + HTTP :53317)
// ============================================================================
struct DropPeer {
    std::wstring alias, ip, model, protocol, fingerprint;
    int port = 53317;
    ULONGLONG lastSeen = 0;
};

static CRITICAL_SECTION g_dropCs;
static volatile LONG g_dropCsInit = 0;
static std::vector<DropPeer> g_dropPeers;
static volatile LONG g_lsRunning = 0;
static std::string g_lsFingerprint;
static std::string g_lsAlias;
static std::wstring g_dropDefaultPeer;

static void DropEnsureInit() {
    EnsureCsOnce(&g_dropCsInit, &g_dropCs);
    if (g_lsAlias.empty()) {
        wchar_t comp[128] = {}; DWORD n = 128;
        if (!GetComputerNameW(comp, &n) || !comp[0]) wcscpy_s(comp, L"StarDesktop-PC");
        g_lsAlias = StToUtf8(comp);
        g_lsFingerprint = "stardesktop-" + g_lsAlias + "-" + std::to_string((unsigned)(GetTickCount64() & 0xFFFF));
    }
}

static std::string LocalSendInfoJson(bool announce) {
    DropEnsureInit();
    return "{\"alias\":\"" + JsonEsc(g_lsAlias) +
           "\",\"version\":\"2.0\",\"deviceModel\":\"StarDesktop\",\"deviceType\":\"desktop\",\"fingerprint\":\"" +
           JsonEsc(g_lsFingerprint) + "\",\"port\":53317,\"protocol\":\"http\",\"download\":false,\"announce\":" +
           (announce ? "true" : "false") + "}";
}

static void LocalSendUpsertPeer(const DropPeer& p) {
    DropEnsureInit();
    if (p.fingerprint == StFromUtf8(g_lsFingerprint) || p.ip.empty()) return;
    EnterCriticalSection(&g_dropCs);
    bool found = false;
    for (auto& e : g_dropPeers) {
        if ((!p.fingerprint.empty() && e.fingerprint == p.fingerprint) || e.ip == p.ip) {
            e = p; found = true; break;
        }
    }
    if (!found) g_dropPeers.push_back(p);
    LeaveCriticalSection(&g_dropCs);
}

static void LocalSendBroadcastAnnounce() {
    DropEnsureInit();
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return;
    int ttl = 2; setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, (const char*)&ttl, sizeof(ttl));
    sockaddr_in dst = {}; dst.sin_family = AF_INET; dst.sin_port = htons(53317);
    inet_pton(AF_INET, "224.0.0.167", &dst.sin_addr);
    std::string msg = LocalSendInfoJson(true);
    sendto(s, msg.data(), (int)msg.size(), 0, (sockaddr*)&dst, sizeof(dst));
    closesocket(s);
}

static DWORD WINAPI LocalSendUdpThread(LPVOID) {
    WSADATA wd = {};
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) return 0;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) { WSACleanup(); return 0; }
    int opt = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
    sockaddr_in bindA = {}; bindA.sin_family = AF_INET; bindA.sin_addr.s_addr = INADDR_ANY; bindA.sin_port = htons(53317);
    if (bind(s, (sockaddr*)&bindA, sizeof(bindA)) == SOCKET_ERROR) { closesocket(s); WSACleanup(); return 0; }
    ip_mreq mreq = {};
    inet_pton(AF_INET, "224.0.0.167", &mreq.imr_multiaddr);
    mreq.imr_interface.s_addr = INADDR_ANY;
    setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char*)&mreq, sizeof(mreq));
    LocalSendBroadcastAnnounce();
    ULONGLONG lastAnn = GetTickCount64();
    while (InterlockedCompareExchange(&g_lsRunning, 1, 1)) {
        fd_set rf; FD_ZERO(&rf); FD_SET(s, &rf);
        timeval tv = { 1, 0 };
        if (select(0, &rf, nullptr, nullptr, &tv) > 0) {
            char buf[4096] = {}; sockaddr_in from = {}; int flen = sizeof(from);
            int n = recvfrom(s, buf, sizeof(buf) - 1, 0, (sockaddr*)&from, &flen);
            if (n > 0) {
                std::string js(buf, n);
                std::string fp = JsonGetStr(js, "fingerprint");
                std::string al = JsonGetStr(js, "alias");
                if (!al.empty() && fp != g_lsFingerprint) {
                    char ipStr[64] = {}; inet_ntop(AF_INET, &from.sin_addr, ipStr, sizeof(ipStr));
                    DropPeer p;
                    p.alias = StFromUtf8(al);
                    p.ip = StFromUtf8(ipStr);
                    p.model = StFromUtf8(JsonGetStr(js, "deviceModel"));
                    p.protocol = L"LocalSend";
                    p.fingerprint = StFromUtf8(fp);
                    p.port = JsonGetInt(js, "port", 53317);
                    p.lastSeen = GetTickCount64();
                    LocalSendUpsertPeer(p);
                }
            }
        }
        ULONGLONG now = GetTickCount64();
        if (now - lastAnn >= 8000) {
            lastAnn = now;
            LocalSendBroadcastAnnounce();
            EnterCriticalSection(&g_dropCs);
            g_dropPeers.erase(std::remove_if(g_dropPeers.begin(), g_dropPeers.end(),
                [now](const DropPeer& p) { return now - p.lastSeen > 45000ULL; }), g_dropPeers.end());
            LeaveCriticalSection(&g_dropCs);
        }
    }
    closesocket(s); WSACleanup();
    return 0;
}

static std::map<std::string, std::wstring> g_lsPendingFiles; // fileId -> filename
static std::string g_lsLastSender = "LocalSend Peer";

static DWORD WINAPI LocalSendHttpThread(LPVOID) {
    WSADATA wd = {};
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) return 0;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) { WSACleanup(); return 0; }
    int opt = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
    sockaddr_in addr = {}; addr.sin_family = AF_INET; addr.sin_addr.s_addr = INADDR_ANY; addr.sin_port = htons(53317);
    if (bind(s, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR || listen(s, 8) == SOCKET_ERROR) {
        closesocket(s); WSACleanup(); return 0;
    }
    DWORD rto = 5000;
    while (InterlockedCompareExchange(&g_lsRunning, 1, 1)) {
        fd_set rf; FD_ZERO(&rf); FD_SET(s, &rf);
        timeval tv = { 1, 0 };
        if (select(0, &rf, nullptr, nullptr, &tv) <= 0) continue;
        sockaddr_in from = {}; int flen = sizeof(from);
        SOCKET cs = accept(s, (sockaddr*)&from, &flen);
        if (cs == INVALID_SOCKET) continue;
        setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, (const char*)&rto, sizeof(rto));
        std::string head; char buf[4096];
        size_t hdrEnd = std::string::npos;
        while (head.size() < 65536) {
            int r = recv(cs, buf, sizeof(buf), 0);
            if (r <= 0) break;
            head.append(buf, r);
            hdrEnd = head.find("\r\n\r\n");
            if (hdrEnd != std::string::npos) break;
        }
        if (hdrEnd != std::string::npos) {
            std::string line1 = head.substr(0, head.find("\r\n"));
            size_t clPos = head.find("Content-Length:"); if (clPos == std::string::npos) clPos = head.find("content-length:");
            long long cl = (clPos != std::string::npos) ? _atoi64(head.c_str() + clPos + 15) : 0;
            auto readSmallBody = [&]() -> std::string {
                std::string b = head.substr(hdrEnd + 4);
                while ((long long)b.size() < cl && b.size() < 262144) {
                    int r = recv(cs, buf, sizeof(buf), 0);
                    if (r <= 0) break;
                    b.append(buf, r);
                }
                return b;
            };
            if (line1.find("/api/localsend/v2/info") != std::string::npos || line1.find("/api/localsend/v2/register") != std::string::npos) {
                std::string body = readSmallBody();
                std::string al = JsonGetStr(body, "alias");
                if (!al.empty()) {
                    char ipStr[64] = {}; inet_ntop(AF_INET, &from.sin_addr, ipStr, sizeof(ipStr));
                    DropPeer p; p.alias = StFromUtf8(al); p.ip = StFromUtf8(ipStr);
                    p.model = StFromUtf8(JsonGetStr(body, "deviceModel")); p.protocol = L"LocalSend";
                    p.fingerprint = StFromUtf8(JsonGetStr(body, "fingerprint"));
                    p.port = JsonGetInt(body, "port", 53317); p.lastSeen = GetTickCount64();
                    LocalSendUpsertPeer(p);
                }
                std::string resp = LocalSendInfoJson(false);
                std::string hdr = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(resp.size()) + "\r\nConnection: close\r\n\r\n";
                send(cs, hdr.data(), (int)hdr.size(), 0); send(cs, resp.data(), (int)resp.size(), 0);
            } else if (line1.find("/api/localsend/v2/prepare-upload") != std::string::npos) {
                std::string body = readSmallBody();
                std::string sender = JsonGetStr(body, "alias");
                if (!sender.empty()) g_lsLastSender = sender;
                std::string sid = StToUtf8(DropGenToken());
                std::string filesResp = "{";
                // Extract file entries ("id":"...","fileName":"...")
                size_t scan = body.find("\"files\"");
                bool first = true;
                while (scan != std::string::npos) {
                    size_t idp = body.find("\"id\"", scan);
                    if (idp == std::string::npos) break;
                    std::string sub = body.substr(idp, imin((size_t)512, body.size() - idp));
                    std::string fid = JsonGetStr(sub, "id");
                    std::string fn  = JsonGetStr(sub, "fileName");
                    if (!fid.empty() && !fn.empty()) {
                        EnterCriticalSection(&g_dropCs);
                        g_lsPendingFiles[fid] = SanitizeFileLeaf(StFromUtf8(fn));
                        LeaveCriticalSection(&g_dropCs);
                        if (!first) filesResp += ",";
                        first = false;
                        filesResp += "\"" + JsonEsc(fid) + "\":\"tok_" + JsonEsc(fid) + "\"";
                    }
                    scan = idp + 4;
                }
                filesResp += "}";
                std::string resp = "{\"sessionId\":\"" + sid + "\",\"files\":" + filesResp + "}";
                std::string hdr = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(resp.size()) + "\r\nConnection: close\r\n\r\n";
                send(cs, hdr.data(), (int)hdr.size(), 0); send(cs, resp.data(), (int)resp.size(), 0);
            } else if (line1.find("/api/localsend/v2/upload") != std::string::npos) {
                std::string fid;
                size_t fp = line1.find("fileId=");
                if (fp != std::string::npos) {
                    size_t fe = line1.find_first_of("& ", fp + 7);
                    fid = line1.substr(fp + 7, fe == std::string::npos ? std::string::npos : fe - (fp + 7));
                }
                std::wstring leaf = L"received_" + std::to_wstring(GetTickCount64() % 100000) + L".bin";
                EnterCriticalSection(&g_dropCs);
                auto it = g_lsPendingFiles.find(fid);
                if (it != g_lsPendingFiles.end()) leaf = it->second;
                LeaveCriticalSection(&g_dropCs);
                std::wstring dst = DropDownloadsDir() + L"\\" + leaf;
                HANDLE f = CreateFileW(dst.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (f != INVALID_HANDLE_VALUE) {
                    long long wrote = 0;
                    if (head.size() > hdrEnd + 4) {
                        DWORD bw = 0; WriteFile(f, head.data() + hdrEnd + 4, (DWORD)(head.size() - (hdrEnd + 4)), &bw, nullptr);
                        wrote += bw;
                    }
                    char ubuf[32768];
                    while (wrote < cl) {
                        int r = recv(cs, ubuf, sizeof(ubuf), 0);
                        if (r <= 0) break;
                        DWORD bw = 0; WriteFile(f, ubuf, (DWORD)r, &bw, nullptr);
                        wrote += bw;
                    }
                    CloseHandle(f);
                    DropRelayOnReceive(StFromUtf8(g_lsLastSender), dst);
                }
                const char* ok = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                send(cs, ok, (int)strlen(ok), 0);
            } else {
                const char* ok = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nOK";
                send(cs, ok, (int)strlen(ok), 0);
            }
        }
        closesocket(cs);
    }
    closesocket(s); WSACleanup();
    return 0;
}

static void LocalSendStart() {
    DropEnsureInit();
    if (InterlockedCompareExchange(&g_lsRunning, 1, 0) == 0) {
        HANDLE t1 = CreateThread(nullptr, 0, LocalSendUdpThread, nullptr, 0, nullptr); if (t1) CloseHandle(t1);
        HANDLE t2 = CreateThread(nullptr, 0, LocalSendHttpThread, nullptr, 0, nullptr); if (t2) CloseHandle(t2);
    } else {
        LocalSendBroadcastAnnounce();
    }
}

struct DropSendJob { DropPeer peer; std::vector<std::wstring> files; };

static DWORD WINAPI DropSendWorker(LPVOID lp) {
    DropSendJob* job = (DropSendJob*)lp;
    if (!job || job->files.empty()) { delete job; return 0; }
    WSADATA wd = {};
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) { delete job; return 0; }
    auto connectPeer = [&]() -> SOCKET {
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET) return INVALID_SOCKET;
        sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons((u_short)job->peer.port);
        inet_pton(AF_INET, StToUtf8(job->peer.ip).c_str(), &a.sin_addr);
        if (connect(s, (sockaddr*)&a, sizeof(a)) == SOCKET_ERROR) { closesocket(s); return INVALID_SOCKET; }
        return s;
    };
    // Build prepare-upload JSON
    std::string filesObj = "{";
    std::vector<std::pair<std::string, std::wstring>> idMap;
    ULONGLONG totalBytes = 0;
    for (size_t i = 0; i < job->files.size(); ++i) {
        WIN32_FILE_ATTRIBUTE_DATA fa = {};
        if (!GetFileAttributesExW(job->files[i].c_str(), GetFileExInfoStandard, &fa)) continue;
        ULONGLONG sz = ((ULONGLONG)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
        totalBytes += sz;
        std::string fid = "f" + std::to_string(i + 1);
        idMap.push_back({ fid, job->files[i] });
        if (idMap.size() > 1) filesObj += ",";
        filesObj += "\"" + fid + "\":{\"id\":\"" + fid + "\",\"fileName\":\"" + JsonEsc(StToUtf8(FileNameOf(job->files[i]))) +
                    "\",\"size\":" + std::to_string(sz) + ",\"fileType\":\"application/octet-stream\"}";
    }
    filesObj += "}";
    std::string prepBody = "{\"info\":" + LocalSendInfoJson(false) + ",\"files\":" + filesObj + "}";
    SOCKET ps = connectPeer();
    int sentOk = 0;
    ULONGLONG t0 = GetTickCount64();
    if (ps != INVALID_SOCKET && !idMap.empty()) {
        std::string req = "POST /api/localsend/v2/prepare-upload HTTP/1.1\r\nHost: " + StToUtf8(job->peer.ip) +
                          "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(prepBody.size()) +
                          "\r\nConnection: close\r\n\r\n" + prepBody;
        send(ps, req.data(), (int)req.size(), 0);
        std::string resp; char buf[4096]; int r;
        while ((r = recv(ps, buf, sizeof(buf), 0)) > 0 && resp.size() < 65536) resp.append(buf, r);
        closesocket(ps);
        std::string sid = JsonGetStr(resp, "sessionId");
        for (const auto& kv : idMap) {
            std::string ftok = JsonGetStr(resp, kv.first);
            if (ftok.empty()) ftok = "tok";
            HANDLE f = CreateFileW(kv.second.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (f == INVALID_HANDLE_VALUE) continue;
            LARGE_INTEGER li = {}; GetFileSizeEx(f, &li);
            SOCKET us = connectPeer();
            if (us != INVALID_SOCKET) {
                std::string ureq = "POST /api/localsend/v2/upload?sessionId=" + sid + "&fileId=" + kv.first + "&token=" + ftok +
                                   " HTTP/1.1\r\nHost: " + StToUtf8(job->peer.ip) +
                                   "\r\nContent-Type: application/octet-stream\r\nContent-Length: " + std::to_string(li.QuadPart) +
                                   "\r\nConnection: close\r\n\r\n";
                send(us, ureq.data(), (int)ureq.size(), 0);
                char fbuf[65536]; DWORD br = 0;
                while (ReadFile(f, fbuf, sizeof(fbuf), &br, nullptr) && br > 0) {
                    if (send(us, fbuf, (int)br, 0) <= 0) break;
                }
                char ack[512]; recv(us, ack, sizeof(ack), 0);
                closesocket(us);
                ++sentOk;
            }
            CloseHandle(f);
        }
    } else if (ps != INVALID_SOCKET) {
        closesocket(ps);
    }
    WSACleanup();
    double secs = imax(0.05, (double)(GetTickCount64() - t0) / 1000.0);
    double mbps = ((double)totalBytes / (1024.0 * 1024.0)) / secs;
    wchar_t msg[192];
    if (sentOk > 0) swprintf_s(msg, L"Sent %d file(s) to %s (%.1f MB/s)", sentOk, job->peer.alias.c_str(), mbps);
    else swprintf_s(msg, L"Could not connect to %s (%s:%d)", job->peer.alias.c_str(), job->peer.ip.c_str(), job->peer.port);
    NotifAdd(L"StarDrop", sentOk > 0 ? L"Transfer complete" : L"Transfer failed", msg, nullptr, sentOk > 0 ? NIIF_INFO : NIIF_WARNING, nullptr);
    delete job;
    return 0;
}

static void DropSendFilesToPeer(const DropPeer& peer, const std::vector<std::wstring>& files) {
    if (files.empty()) return;
    auto* job = new DropSendJob{ peer, files };
    HANDLE th = CreateThread(nullptr, 0, DropSendWorker, job, 0, nullptr);
    if (th) CloseHandle(th); else delete job;
    TipShow(L"StarDrop sending...", L"Sending " + std::to_wstring(files.size()) + L" file(s) to " + peer.alias, 0, false, nullptr, 0, nullptr);
}

static void DropRelayOnReceive(const std::wstring& sender, const std::wstring& savedFile) {
    NotifAdd(L"StarDrop", L"Received from " + sender, FileNameOf(savedFile) + L" saved to Downloads\\StarDrop", nullptr, NIIF_INFO, nullptr);
    RelayLoad();
    for (const auto& r : g_relayRules) {
        if (r.sourceMatch == L"*" || Lower(sender).find(Lower(r.sourceMatch)) != std::wstring::npos) {
            if (r.targetKind == L"folder") {
                CreateDirectoryW(r.targetVal.c_str(), nullptr);
                CopyFileW(savedFile.c_str(), (r.targetVal + L"\\" + FileNameOf(savedFile)).c_str(), FALSE);
            } else if (r.targetKind == L"peer") {
                DropEnsureInit();
                DropPeer matchedPeer; bool foundPeer = false;
                EnterCriticalSection(&g_dropCs);
                for (const auto& p : g_dropPeers) {
                    if (Lower(p.alias).find(Lower(r.targetVal)) != std::wstring::npos || p.ip == r.targetVal) {
                        matchedPeer = p; foundPeer = true;
                        break;
                    }
                }
                LeaveCriticalSection(&g_dropCs);
                if (foundPeer) DropSendFilesToPeer(matchedPeer, { savedFile });
            }
        }
    }
}

static std::wstring DetectInstalledNekoDrop() {
    static const wchar_t* kPaths[] = {
        L"\\Programs\\nekodrop\\nekodrop.exe",
        L"\\nekodrop\\nekodrop.exe"
    };
    wchar_t la[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH)) {
        for (auto* p : kPaths) {
            std::wstring full = std::wstring(la) + p;
            if (GetFileAttributesW(full.c_str()) != INVALID_FILE_ATTRIBUTES) return full;
        }
    }
    if (GetFileAttributesW(L"C:\\Program Files\\nekodrop\\nekodrop.exe") != INVALID_FILE_ATTRIBUTES)
        return L"C:\\Program Files\\nekodrop\\nekodrop.exe";
    return L"";
}

// ============================================================================
// 5.6 AirDrop / NekoDrop-Style Visual Radar Overlay (:drop / :radar)
// ============================================================================
static const wchar_t* CLS_DROPRADAR = L"StarDesktopDropRadar";
static HWND g_radarWnd = nullptr;
static std::vector<std::wstring> g_radarQueue;
static float g_radarPhase = 0.f;
static bool g_radarDrag = false;
static POINT g_radarDragPt = { 0, 0 };

static std::vector<DropPeer> DropPeersSnapshot() {
    DropEnsureInit();
    EnterCriticalSection(&g_dropCs);
    auto copy = g_dropPeers;
    LeaveCriticalSection(&g_dropCs);
    return copy;
}

static void DropRadarPasteClipboard(HWND h) {
    if (!OpenClipboard(h)) return;
    if (IsClipboardFormatAvailable(CF_HDROP)) {
        HANDLE hd = GetClipboardData(CF_HDROP);
        if (hd) {
            UINT n = DragQueryFileW((HDROP)hd, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < n && i < 32; ++i) {
                wchar_t buf[MAX_PATH] = {};
                if (DragQueryFileW((HDROP)hd, i, buf, MAX_PATH)) g_radarQueue.push_back(buf);
            }
        }
    } else if (IsClipboardFormatAvailable(CF_DIB)) {
        HANDLE hd = GetClipboardData(CF_DIB);
        if (hd) {
            SIZE_T gsz = GlobalSize(hd);
            BITMAPINFO* bi = (gsz >= sizeof(BITMAPINFOHEADER)) ? (BITMAPINFO*)GlobalLock(hd) : nullptr;
            if (bi) {
                size_t pal = (bi->bmiHeader.biBitCount <= 8) ? (size_t)(bi->bmiHeader.biClrUsed ? bi->bmiHeader.biClrUsed : (1u << bi->bmiHeader.biBitCount)) * sizeof(RGBQUAD) : 0;
                HBITMAP hb = nullptr;
                if (bi->bmiHeader.biSize >= sizeof(BITMAPINFOHEADER) && (size_t)bi->bmiHeader.biSize + pal < (size_t)gsz) {
                    BYTE* bits = (BYTE*)bi + bi->bmiHeader.biSize + pal;
                    HDC dc = GetDC(nullptr);
                    hb = CreateDIBitmap(dc, &bi->bmiHeader, CBM_INIT, bits, bi, DIB_RGB_COLORS);
                    if (dc) ReleaseDC(nullptr, dc);
                }
                GlobalUnlock(hd);
                if (hb) {
                    wchar_t td[MAX_PATH] = {}; GetTempPathW(MAX_PATH, td);
                    std::wstring sp = std::wstring(td) + L"StarDrop-Shot-" + std::to_wstring(GetTickCount64() % 100000) + L".png";
                    Bitmap* gb = WrapHBitmap(hb);
                    if (gb && SavePng(gb, sp)) g_radarQueue.push_back(sp);
                    delete gb; DeleteObject(hb);
                }
            }
        }
    } else if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        HANDLE ht = GetClipboardData(CF_UNICODETEXT);
        if (ht) {
            const wchar_t* p = (const wchar_t*)GlobalLock(ht);
            if (p && p[0]) {
                std::wstring txt(p, wcsnlen(p, 65536));
                GlobalUnlock(ht);
                if (GetFileAttributesW(Trim(txt).c_str()) != INVALID_FILE_ATTRIBUTES) g_radarQueue.push_back(Trim(txt));
                else {
                    wchar_t td[MAX_PATH] = {}; GetTempPathW(MAX_PATH, td);
                    std::wstring tp = std::wstring(td) + L"StarDrop-Note-" + std::to_wstring(GetTickCount64() % 100000) + L".txt";
                    std::string u8 = StToUtf8(txt);
                    HANDLE f = CreateFileW(tp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                    if (f != INVALID_HANDLE_VALUE) { DWORD bw = 0; WriteFile(f, u8.data(), (DWORD)u8.size(), &bw, nullptr); CloseHandle(f); g_radarQueue.push_back(tp); }
                }
            } else GlobalUnlock(ht);
        }
    }
    CloseClipboard();
    InvalidateRect(h, nullptr, FALSE);
}

static LRESULT CALLBACK DropRadarProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto peerCenter = [](int i, int n, int cx, int cy) -> POINT {
        double ang = -1.5707963 + (2.0 * 3.14159265 * (double)i) / (double)imax(1, n);
        double rad = 112.0;
        return { cx + (int)(cos(ang) * rad), cy + (int)(sin(ang) * rad) };
    };
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_TIMER:
        if (w == 1) { g_radarPhase += 0.035f; if (g_radarPhase > 1.f) g_radarPhase -= 1.f; InvalidateRect(h, nullptr, FALSE); }
        return 0;
    case WM_DROPFILES: {
        HDROP dr = (HDROP)w;
        UINT n = DragQueryFileW(dr, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < n && i < 64; ++i) {
            wchar_t p[MAX_PATH] = {};
            if (DragQueryFileW(dr, i, p, MAX_PATH)) g_radarQueue.push_back(p);
        }
        DragFinish(dr);
        InvalidateRect(h, nullptr, FALSE);
        return 0; }
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { DestroyWindow(h); return 0; }
        if (w == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) { DropRadarPasteClipboard(h); return 0; }
        if (w == VK_RETURN && !g_radarQueue.empty()) {
            auto peers = DropPeersSnapshot();
            for (const auto& p : peers) {
                if (g_dropDefaultPeer.empty() || p.alias == g_dropDefaultPeer) { DropSendFilesToPeer(p, g_radarQueue); break; }
            }
            return 0;
        }
        return 0;
    case WM_LBUTTONDOWN: {
        int mx = (short)LOWORD(l), my = (short)HIWORD(l);
        RECT rc; GetClientRect(h, &rc);
        if (my < 36) {
            if (mx >= rc.right - 32) { DestroyWindow(h); return 0; }
            g_radarDrag = true; g_radarDragPt = { mx, my }; SetCapture(h);
            return 0;
        }
        if (my >= rc.bottom - 42) {
            int bw = (rc.right - 42) / 4;
            int idx = (mx - 12) / imax(1, bw + 6);
            if (idx == 0) { ShareStartFile(g_radarQueue.empty() ? L"" : g_radarQueue[0]); }
            else if (idx == 1) { LocalSendBroadcastAnnounce(); TipShow(L"StarDrop Radar", L"Rescanning LAN peers (LocalSend v2 multicast)...", 0, false, nullptr, 0, nullptr); }
            else if (idx == 2) { AirBridgeFlyoutShow(); }
            else if (idx == 3) { g_radarQueue.clear(); InvalidateRect(h, nullptr, FALSE); }
            return 0;
        }
        auto peers = DropPeersSnapshot();
        int cx = rc.right / 2, cy = 190;
        for (int i = 0; i < (int)peers.size(); ++i) {
            POINT pc = peerCenter(i, (int)peers.size(), cx, cy);
            if ((mx - pc.x) * (mx - pc.x) + (my - pc.y) * (my - pc.y) <= 32 * 32) {
                if (g_radarQueue.empty()) {
                    OPENFILENAMEW ofn = { sizeof(ofn) };
                    wchar_t fb[MAX_PATH] = {};
                    ofn.hwndOwner = h; ofn.lpstrFilter = L"All Files\0*.*\0"; ofn.lpstrFile = fb; ofn.nMaxFile = MAX_PATH;
                    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
                    if (GetOpenFileNameW(&ofn)) g_radarQueue.push_back(fb);
                }
                if (!g_radarQueue.empty()) DropSendFilesToPeer(peers[(size_t)i], g_radarQueue);
                return 0;
            }
        }
        return 0; }
    case WM_RBUTTONUP: {
        int mx = (short)LOWORD(l), my = (short)HIWORD(l);
        RECT rc; GetClientRect(h, &rc);
        auto peers = DropPeersSnapshot();
        int cx = rc.right / 2, cy = 190;
        for (int i = 0; i < (int)peers.size(); ++i) {
            POINT pc = peerCenter(i, (int)peers.size(), cx, cy);
            if ((mx - pc.x) * (mx - pc.x) + (my - pc.y) * (my - pc.y) <= 32 * 32) {
                g_dropDefaultPeer = peers[(size_t)i].alias;
                TipShow(L"Default StarDrop device", L"Set default target to " + g_dropDefaultPeer + L" (press Enter to send).", 0, false, nullptr, 0, nullptr);
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
        }
        return 0; }
    case WM_MOUSEMOVE:
        if (g_radarDrag && (w & MK_LBUTTON)) {
            POINT sp; GetCursorPos(&sp);
            SetWindowPos(h, HWND_TOPMOST, sp.x - g_radarDragPt.x, sp.y - g_radarDragPt.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (g_radarDrag) { g_radarDrag = false; ReleaseCapture(); }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        {
            Graphics g(mem); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
            FillRectC(g, RGB(14, 18, 26), 0, 0, rc.right, rc.bottom);
            FillRectC(g, C_ACCENT, 0, 0, rc.right, 3);
            Pen bp(Color(90, 255, 255, 255), 1.f); g.DrawRectangle(&bp, 0, 0, rc.right - 1, rc.bottom - 1);
            DrawTextC(g, L"StarDrop Radar  ·  LocalSend v2 + QR Web Drop", RGB(240, 246, 252), RectF(14.f, 10.f, (REAL)rc.right - 48.f, 22.f), 10.f, true);
            DrawTextC(g, L"\u2715", RGB(160, 175, 195), RectF((REAL)(rc.right - 30), 8.f, 22.f, 22.f), 10.f, false, StringAlignmentCenter);
            int cx = rc.right / 2, cy = 190;
            for (int r = 1; r <= 3; ++r) {
                int rad = r * 44;
                Pen rp(Color(45, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)), 1.2f);
                g.DrawEllipse(&rp, cx - rad, cy - rad, rad * 2, rad * 2);
            }
            int pulseR = (int)(26.f + g_radarPhase * 124.f);
            BYTE pulseA = (BYTE)((1.f - g_radarPhase) * 140.f);
            Pen pp(Color(pulseA, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)), 2.f);
            g.DrawEllipse(&pp, cx - pulseR, cy - pulseR, pulseR * 2, pulseR * 2);
            SolidBrush cb(ToColor(C_ACCENT)); g.FillEllipse(&cb, cx - 26, cy - 26, 52, 52);
            DrawTextC(g, L"PC", RGB(12, 16, 22), RectF((REAL)(cx - 26), (REAL)(cy - 10), 52.f, 20.f), 11.f, true, StringAlignmentCenter);

            auto peers = DropPeersSnapshot();
            if (peers.empty()) {
                DrawTextC(g, L"Scanning LAN for LocalSend / StarDesktop peers...\nOr click QR Web Drop below for any iPhone/Android browser",
                          RGB(150, 165, 185), RectF(20.f, 326.f, (REAL)rc.right - 40.f, 36.f), 8.5f, false, StringAlignmentCenter);
            } else {
                for (int i = 0; i < (int)peers.size(); ++i) {
                    POINT pc = peerCenter(i, (int)peers.size(), cx, cy);
                    bool isDef = (!g_dropDefaultPeer.empty() && peers[(size_t)i].alias == g_dropDefaultPeer);
                    SolidBrush pb(isDef ? Color(230, 56, 189, 120) : Color(230, 38, 52, 74));
                    g.FillEllipse(&pb, pc.x - 26, pc.y - 26, 52, 52);
                    Pen pbp(ToColor(isDef ? RGB(130, 255, 185) : C_ACCENT), 1.6f);
                    g.DrawEllipse(&pbp, pc.x - 26, pc.y - 26, 52, 52);
                    DrawTextC(g, peers[(size_t)i].alias.substr(0, 10), RGB(242, 248, 255), RectF((REAL)(pc.x - 42), (REAL)(pc.y + 28), 84.f, 16.f), 8.f, true, StringAlignmentCenter);
                    DrawTextC(g, peers[(size_t)i].protocol, RGB(150, 170, 195), RectF((REAL)(pc.x - 24), (REAL)(pc.y - 8), 48.f, 16.f), 7.f, true, StringAlignmentCenter);
                }
                DrawTextC(g, std::to_wstring(peers.size()) + L" peer(s) ready  ·  Click bubble to send  ·  Right-click sets default",
                          RGB(150, 165, 185), RectF(16.f, 336.f, (REAL)rc.right - 32.f, 20.f), 8.5f, false, StringAlignmentCenter);
            }
            std::wstring qtxt = g_radarQueue.empty()
                ? L"Queue empty — drop files here or press Ctrl+V (files / screenshot / text)"
                : (L"Ready to send (" + std::to_wstring(g_radarQueue.size()) + L"): " + FileNameOf(g_radarQueue[0]) + (g_radarQueue.size() > 1 ? L" +" + std::to_wstring(g_radarQueue.size() - 1) : L""));
            FillRectC(g, RGB(24, 30, 42), 12, 362, rc.right - 24, 28);
            DrawTextC(g, qtxt, RGB(220, 232, 248), RectF(20.f, 366.f, (REAL)rc.right - 40.f, 20.f), 8.5f);
            int by = rc.bottom - 36, bw = (rc.right - 42) / 4;
            const wchar_t* bl[4] = { L"QR Web Drop", L"Rescan LAN", L"AirBridge", L"Clear Queue" };
            for (int i = 0; i < 4; ++i) {
                int bx = 12 + i * (bw + 6);
                FillRectC(g, i == 0 ? C_ACCENT : RGB(34, 42, 58), bx, by, bw, 26);
                DrawTextC(g, bl[i], i == 0 ? RGB(14, 18, 24) : RGB(235, 240, 248), RectF((REAL)bx, (REAL)by, (REAL)bw, 26.f), 8.5f, true, StringAlignmentCenter);
            }
        }
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps); return 0; }
    case WM_NCDESTROY: KillTimer(h, 1); g_radarWnd = nullptr; g_radarDrag = false; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void DropRadarOpenWithFiles(const std::vector<std::wstring>& files) {
    LocalSendStart();
    for (const auto& f : files) if (!f.empty()) g_radarQueue.push_back(f);
    if (g_radarWnd && IsWindow(g_radarWnd)) {
        ForceForeground(g_radarWnd); InvalidateRect(g_radarWnd, nullptr, FALSE); return;
    }
    WNDCLASSEXW wc = { sizeof(wc), 0, DropRadarProc, 0, 0, g_inst, nullptr, LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, CLS_DROPRADAR, nullptr };
    RegisterClassExW(&wc);
    int w = 420, h = 440;
    g_radarWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_ACCEPTFILES, CLS_DROPRADAR, L"StarDrop Radar",
                                 WS_POPUP | WS_VISIBLE, (g_scrW - w) / 2, (g_scrH - h) / 2, w, h, nullptr, nullptr, g_inst, nullptr);
    if (g_radarWnd) {
        DWORD pref = 2; DwmSetWindowAttribute(g_radarWnd, 33, &pref, sizeof(pref));
        SetTimer(g_radarWnd, 1, 40, nullptr);
        ForceForeground(g_radarWnd);
    }
}

// ============================================================================
// 5.7 Widgets 2.0 Helper: Interactive Desktop Checklist Toggle & Sparkline Cards
// ============================================================================
static std::wstring ChecklistToggleLine(const std::wstring& body, int lineIdx) {
    std::vector<std::wstring> lines;
    size_t pos = 0;
    while (pos <= body.size()) {
        size_t nl = body.find(L'\n', pos);
        if (nl == std::wstring::npos) { lines.push_back(body.substr(pos)); break; }
        lines.push_back(body.substr(pos, nl - pos));
        pos = nl + 1;
    }
    if (lineIdx >= 0 && lineIdx < (int)lines.size()) {
        std::wstring& ln = lines[(size_t)lineIdx];
        if (ln.compare(0, 3, L"[ ]") == 0) ln.replace(0, 3, L"[x]");
        else if (ln.compare(0, 3, L"[x]") == 0 || ln.compare(0, 3, L"[X]") == 0) ln.replace(0, 3, L"[ ]");
        else if (ln.compare(0, 1, L"\u2610") == 0) ln.replace(0, 1, L"\u2611");
        else if (ln.compare(0, 1, L"\u2611") == 0) ln.replace(0, 1, L"\u2610");
    }
    std::wstring out;
    for (size_t i = 0; i < lines.size(); ++i) { if (i) out.push_back(L'\n'); out += lines[i]; }
    return out;
}
