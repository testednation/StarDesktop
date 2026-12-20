#pragma once
// ---- 4.77.0 integration: content index manager, FTP/WebDAV/central-index
// commands, merging extra result sources into UltraSearch.
// Included after feat_v470_perf.h. Worker threads only; opt-in/off default.

static std::wstring Ci477DirPath() {
    wchar_t lad[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, lad))) return L"";
    std::wstring d = std::wstring(lad) + L"\\StarDesktop";
    CreateDirectoryW(d.c_str(), nullptr);
    d += L"\\content-index";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}
static Ci477Index g_ci477;
static volatile LONG g_ci477Loaded = 0;
static volatile LONG g_ci477Indexing = 0;
static volatile LONG g_ci477Cancel = 0;
static std::wstring g_ci477Status = L"off";
static CRITICAL_SECTION g_ci477StatusCs;
static bool g_ci477StatusCsReady = false;
static void Ci477SetStatus(const std::wstring& s) {
    if (!g_ci477StatusCsReady) { InitializeCriticalSection(&g_ci477StatusCs); g_ci477StatusCsReady = true; }
    EnterCriticalSection(&g_ci477StatusCs); g_ci477Status = s; LeaveCriticalSection(&g_ci477StatusCs);
}
static std::wstring Ci477GetStatus() {
    if (!g_ci477StatusCsReady) return g_ci477Status;
    EnterCriticalSection(&g_ci477StatusCs); std::wstring s = g_ci477Status; LeaveCriticalSection(&g_ci477StatusCs);
    return s;
}
static bool Ci477EnsureLoaded() {
    if (InterlockedCompareExchange(&g_ci477Loaded, 0, 0)) return true;
    std::wstring d = Ci477DirPath();
    if (d.empty() || !g_ci477.Open(d)) return false;
    g_ci477.Load();
    InterlockedExchange(&g_ci477Loaded, 1);
    return true;
}
static bool Ci477TextLike(const std::wstring& ext) {
    static const wchar_t* kExts[] = {
        L".txt", L".md", L".log", L".csv", L".tsv", L".json", L".xml", L".html", L".htm",
        L".css", L".js", L".ts", L".tsx", L".jsx", L".c", L".h", L".cpp", L".hpp", L".cs",
        L".py", L".rs", L".go", L".java", L".sh", L".bat", L".cmd", L".ps1", L".ini",
        L".cfg", L".yaml", L".yml", L".toml", L".sql", L".rtf", L".srt", L".vtt", L".tex" };
    for (auto e : kExts) if (ext == e) return true;
    return false;
}
static std::wstring Ci477ExtractText(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return L"";
    LARGE_INTEGER li = {};
    if (!GetFileSizeEx(f, &li) || li.QuadPart <= 0) { CloseHandle(f); return L""; }
    size_t want = (size_t)((ULONGLONG)li.QuadPart < 8ULL * 1024 * 1024 ? (ULONGLONG)li.QuadPart : 8ULL * 1024 * 1024);
    std::string raw(want, '\0'); DWORD rd = 0;
    bool ok = ReadFile(f, &raw[0], (DWORD)want, &rd, nullptr) && rd > 0;
    CloseHandle(f);
    if (!ok) return L"";
    raw.resize(rd);
    std::wstring text;
    if (rd >= 2 && (BYTE)raw[0] == 0xFF && (BYTE)raw[1] == 0xFE) {
        text.assign((const wchar_t*)(raw.data() + 2), (rd - 2) / 2);
    } else if (rd >= 2 && (BYTE)raw[0] == 0xFE && (BYTE)raw[1] == 0xFF) {
        for (size_t i = 2; i + 1 < rd; i += 2)
            text.push_back((wchar_t)(((BYTE)raw[i] << 8) | (BYTE)raw[i + 1]));
    } else {
        size_t chk = rd < 1024 ? rd : 1024;
        for (size_t i = 0; i < chk; ++i) if (raw[i] == '\0') return L"";
        text = StFromUtf8(raw);
    }
    std::wstring ext = ExtOf(path);
    if (ext == L".html" || ext == L".htm" || ext == L".xml") {
        std::wstring clean; clean.reserve(text.size());
        bool inTag = false;
        for (wchar_t c : text) {
            if (c == L'<') { inTag = true; clean.push_back(L' '); }
            else if (c == L'>') inTag = false;
            else if (!inTag) clean.push_back(c);
        }
        text = std::move(clean);
    }
    return text;
}
static std::vector<std::wstring> Ci477Roots() {
    std::wstring cfg = RegGetStr(L"ContentIndexRoots");
    std::vector<std::wstring> roots;
    if (!cfg.empty()) {
        size_t at = 0;
        while (at < cfg.size()) {
            size_t sc = cfg.find(L';', at);
            if (sc == std::wstring::npos) sc = cfg.size();
            std::wstring r = Trim(cfg.substr(at, sc - at));
            if (!r.empty()) roots.push_back(r);
            at = sc + 1;
        }
        if (!roots.empty()) return roots;
    }
    std::wstring home = HomeDirW();
    roots.push_back(home + L"\\Documents");
    roots.push_back(home + L"\\Desktop");
    roots.push_back(home + L"\\Downloads");
    return roots;
}
static void Ci477Walk(const std::wstring& dir, int depth, size_t& scanned, size_t& updated) {
    if (depth > 24 || InterlockedCompareExchange(&g_ci477Cancel, 0, 0)) return;
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &fd,
                                FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    std::vector<std::wstring> sub;
    do {
        if (InterlockedCompareExchange(&g_ci477Cancel, 0, 0)) break;
        const wchar_t* nm = fd.cFileName;
        if (nm[0] == L'.' && (nm[1] == 0 || (nm[1] == L'.' && nm[2] == 0))) continue;
        std::wstring full = dir + L"\\" + nm;
        bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        bool isReparse = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        if (isDir) { if (!isReparse) sub.push_back(full); continue; }
        if (!Ci477TextLike(ExtOf(full))) continue;
        ++scanned;
        ULONGLONG mtime = ((ULONGLONG)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
        ULONGLONG size = ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        if (!g_ci477.NeedsUpdate(full, mtime, size)) continue;
        std::wstring text = Ci477ExtractText(full);
        if (text.empty()) { g_ci477.Remove(full); continue; }
        if (g_ci477.AddOrUpdate(full, mtime, size, text)) ++updated;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    for (auto& s : sub) Ci477Walk(s, depth + 1, scanned, updated);
}
static DWORD WINAPI Ci477Thread(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    if (!Ci477EnsureLoaded()) {
        Ci477SetStatus(L"could not open index folder");
        InterlockedExchange(&g_ci477Indexing, 0);
        return 0;
    }
    size_t scanned = 0, updated = 0;
    for (auto& root : Ci477Roots()) {
        if (InterlockedCompareExchange(&g_ci477Cancel, 0, 0)) break;
        if (GetFileAttributesW(root.c_str()) != INVALID_FILE_ATTRIBUTES)
            Ci477Walk(root, 0, scanned, updated);
    }
    g_ci477.Save();
    Ci477Stats st = g_ci477.Stats();
    Ci477SetStatus(std::wstring(InterlockedCompareExchange(&g_ci477Cancel, 0, 0) ? L"cancelled · " : L"ready · ") +
                   std::to_wstring(st.docs) + L" docs, " + std::to_wstring(st.terms) +
                   L" terms (" + std::to_wstring(updated) + L" updated, " +
                   std::to_wstring(scanned) + L" scanned)");
    InterlockedExchange(&g_ci477Indexing, 0);
    return 0;
}
static void Ci477StartIndexing() {
    if (InterlockedCompareExchange(&g_ci477Indexing, 1, 0) != 0) return;
    InterlockedExchange(&g_ci477Cancel, 0);
    Ci477SetStatus(L"indexing…");
    HANDLE th = CreateThread(nullptr, 0, Ci477Thread, nullptr, 0, nullptr);
    if (th) CloseHandle(th);
    else InterlockedExchange(&g_ci477Indexing, 0);
}
static void ContentIndex477Command(const std::wstring& argRaw) {
    std::wstring a = Trim(argRaw);
    std::wstring low = Lower(a);
    auto tip = [](const std::wstring& t) { TipShow(L"Content index", t, 0, false, nullptr, 0, nullptr); };
    if (low == L"on" || low == L"rebuild") {
        RegSetDword(L"ContentIndexOn", 1);
        Ci477StartIndexing();
        tip(L"ON — indexing text/code in Documents/Desktop/Downloads in the background "
            L"(roots: :contentindex roots <path>;<path>). Content queries merge index hits.");
        return;
    }
    if (low == L"off") {
        RegSetDword(L"ContentIndexOn", 0);
        InterlockedExchange(&g_ci477Cancel, 1);
        Ci477SetStatus(L"off");
        tip(L"OFF — index kept on disk; content search is on-demand scan only.");
        return;
    }
    if (low.rfind(L"roots", 0) == 0) {
        std::wstring roots = Trim(a.substr(5));
        if (!roots.empty()) {
            RegSetStr(L"ContentIndexRoots", roots.c_str());
            tip(L"Roots set: " + roots + L" — run :contentindex rebuild.");
        } else {
            std::wstring cur;
            for (auto& r : Ci477Roots()) { if (!cur.empty()) cur += L";"; cur += r; }
            tip(L"Roots: " + cur);
        }
        return;
    }
    bool on = RegGetDword(L"ContentIndexOn", 0) != 0;
    if (on && Ci477EnsureLoaded()) {
        Ci477Stats st = g_ci477.Stats();
        tip(L"ON · " + Ci477GetStatus() + L" · " + std::to_wstring(st.docs) + L" docs / " +
            std::to_wstring(st.terms) + L" terms · " + Ci477DirPath());
    } else {
        tip(L"OFF (opt-in). :contentindex on starts background indexing; content queries then "
            L"merge instant index hits with the on-demand scan.");
    }
}

// ------------------------------------------------- pending network results
static std::vector<UltraRow> g_net477Pending;
static CRITICAL_SECTION g_net477Cs;
static bool g_net477CsReady = false;
static void Net477PushPending(std::vector<UltraRow> rows) {
    if (!g_net477CsReady) { InitializeCriticalSection(&g_net477Cs); g_net477CsReady = true; }
    EnterCriticalSection(&g_net477Cs);
    g_net477Pending = std::move(rows);
    LeaveCriticalSection(&g_net477Cs);
}
static thread_local bool g_ultra477InMerge = false;
static void Ultra477MergeExtras(const std::wstring& nameQ, const std::wstring& cq,
                                std::vector<UltraRow>& matched) {
    if (g_ultra477InMerge) return;
    g_ultra477InMerge = true;
    auto merge = [&](std::vector<UltraRow>& extra) {
        for (auto& r : extra) {
            bool dup = false;
            for (auto& m : matched)
                if (m.fullPath == r.fullPath && m.matchWhere == r.matchWhere) { dup = true; break; }
            if (!dup) matched.push_back(std::move(r));
        }
    };
    if (g_net477CsReady) {
        std::vector<UltraRow> pend;
        EnterCriticalSection(&g_net477Cs);
        pend.swap(g_net477Pending);
        LeaveCriticalSection(&g_net477Cs);
        if (!pend.empty()) merge(pend);
    }
    if (!cq.empty() && RegGetDword(L"ContentIndexOn", 0) && Ci477EnsureLoaded()) {
        std::vector<UltraRow> hits;
        Ci477QueryOpts qo; qo.maxResults = 500;
        if (g_ci477.Query(cq, qo, hits)) {
            std::vector<UltraRow> live;
            for (auto& r : hits) {
                if (GetFileAttributesW(r.fullPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
                    g_ci477.Remove(r.fullPath);
                    continue;
                }
                if (r.matchWhere.empty()) r.matchWhere = L"content index";
                live.push_back(std::move(r));
            }
            merge(live);
        }
    }
    std::wstring remoteHost = RegGetStr(L"IndexRemoteHost");
    if (!remoteHost.empty() && RegGetDword(L"IndexRemoteOn", 0) && !Trim(nameQ).empty()) {
        std::vector<UltraRow> remote;
        std::wstring status;
        int port = (int)RegGetDword(L"IndexRemotePort", 8975);
        if (Idx477QueryRemote(remoteHost, port, RegGetStr(L"IndexRemoteToken"),
                              Trim(nameQ), remote, status, 4000))
            merge(remote);
    }
    g_ultra477InMerge = false;
}

// ------------------------------------------------------- FTP / WebDAV cmds
struct Net477Job {
    int kind = 0;
    Ftp477Config ftp;
    Dav477Config dav;
    std::wstring nameQ, contentQ, label;
};
static DWORD WINAPI Net477Thread(LPVOID p) {
    Net477Job* job = (Net477Job*)p;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    std::vector<UltraRow> rows;
    std::wstring status;
    bool ok = job->kind == 0
        ? Ftp477Search(job->ftp, job->nameQ, job->contentQ, rows, status, nullptr)
        : Dav477Search(job->dav, job->nameQ, job->contentQ, rows, status, nullptr);
    size_t n = rows.size();
    if (ok && n) Net477PushPending(std::move(rows));
    TipShow(job->label,
            ok ? (std::to_wstring(n) + L" result(s) — open :ultrasearch and search to see them merged. " + status)
               : (L"Failed: " + status),
            0, false, nullptr, 0, nullptr);
    delete job;
    return 0;
}
static void Net477RunAsync(Net477Job* job) {
    HANDLE th = CreateThread(nullptr, 0, Net477Thread, job, 0, nullptr);
    if (th) CloseHandle(th);
    else { delete job; TipShow(L"Search", L"Could not start worker thread.", 0, false, nullptr, 0, nullptr); }
}
static void Ftp477Command(const std::wstring& argRaw, bool forceTls) {
    std::wstring a = Trim(argRaw);
    auto tip = [](const std::wstring& t) { TipShow(L"FTP search", t, 0, false, nullptr, 0, nullptr); };
    if (a.empty() || Lower(a) == L"help") {
        tip(L"Usage: :ftpsearch [ftps://]host[:port][/root] [name query] [content:text] · "
            L"credentials: :ftpsearch user <name> / pass <password> (stored, never shown).");
        return;
    }
    std::wstring low = Lower(a);
    if (low.rfind(L"user ", 0) == 0) { RegSetStr(L"FtpUser", Trim(a.substr(5)).c_str()); tip(L"FTP user saved."); return; }
    if (low.rfind(L"pass ", 0) == 0) { RegSetStr(L"FtpPass", Trim(a.substr(5)).c_str()); tip(L"FTP password saved (not shown)."); return; }
    size_t sp = a.find(L' ');
    std::wstring target = sp == std::wstring::npos ? a : a.substr(0, sp);
    std::wstring rest = sp == std::wstring::npos ? L"" : Trim(a.substr(sp + 1));
    Net477Job* job = new Net477Job();
    job->kind = 0;
    job->label = L"FTP search";
    job->ftp.useTls = forceTls;
    std::wstring t = target;
    std::wstring tl = Lower(t);
    if (tl.rfind(L"ftps://", 0) == 0) { job->ftp.useTls = true; t = t.substr(7); }
    else if (tl.rfind(L"ftp://", 0) == 0) t = t.substr(6);
    size_t slash = t.find(L'/');
    std::wstring hostPort = slash == std::wstring::npos ? t : t.substr(0, slash);
    job->ftp.root = slash == std::wstring::npos ? L"/" : t.substr(slash);
    size_t colon = hostPort.rfind(L':');
    if (colon != std::wstring::npos) {
        job->ftp.host = hostPort.substr(0, colon);
        job->ftp.port = _wtoi(hostPort.substr(colon + 1).c_str());
        if (job->ftp.port <= 0) job->ftp.port = job->ftp.useTls ? 990 : 21;
        if (job->ftp.port == 990) job->ftp.implicitTls = true;
    } else {
        job->ftp.host = hostPort;
        job->ftp.port = 21;
    }
    job->ftp.user = RegGetStr(L"FtpUser");
    if (job->ftp.user.empty()) job->ftp.user = L"anonymous";
    job->ftp.pass = RegGetStr(L"FtpPass");
    size_t cp = Lower(rest).find(L"content:");
    if (cp != std::wstring::npos) {
        job->contentQ = Trim(rest.substr(cp + 8));
        job->nameQ = Trim(rest.substr(0, cp));
        job->ftp.contentSearch = !job->contentQ.empty();
    } else job->nameQ = rest;
    tip(L"Searching " + job->ftp.host + job->ftp.root + L" in the background…");
    Net477RunAsync(job);
}
static void Dav477Command(const std::wstring& argRaw) {
    std::wstring a = Trim(argRaw);
    auto tip = [](const std::wstring& t) { TipShow(L"WebDAV search", t, 0, false, nullptr, 0, nullptr); };
    if (a.empty() || Lower(a) == L"help") {
        tip(L"Usage: :davsearch <https://host/library> [name query] [content:text] · "
            L"SharePoint/OneDrive via WebDAV where app-password/Bearer is accepted (no OAuth/Graph). "
            L"Credentials: :davsearch user <name> / pass <password> / bearer <token>.");
        return;
    }
    std::wstring low = Lower(a);
    if (low.rfind(L"user ", 0) == 0) { RegSetStr(L"DavUser", Trim(a.substr(5)).c_str()); tip(L"WebDAV user saved."); return; }
    if (low.rfind(L"pass ", 0) == 0) { RegSetStr(L"DavPass", Trim(a.substr(5)).c_str()); tip(L"WebDAV password saved (not shown)."); return; }
    if (low.rfind(L"bearer ", 0) == 0) { RegSetStr(L"DavBearer", Trim(a.substr(7)).c_str()); tip(L"Bearer token saved (not shown)."); return; }
    size_t sp = a.find(L' ');
    Net477Job* job = new Net477Job();
    job->kind = 1;
    job->label = L"WebDAV search";
    job->dav.url = sp == std::wstring::npos ? a : a.substr(0, sp);
    std::wstring rest = sp == std::wstring::npos ? L"" : Trim(a.substr(sp + 1));
    size_t cp = Lower(rest).find(L"content:");
    if (cp != std::wstring::npos) {
        job->contentQ = Trim(rest.substr(cp + 8));
        job->nameQ = Trim(rest.substr(0, cp));
        job->dav.contentSearch = !job->contentQ.empty();
    } else job->nameQ = rest;
    job->dav.user = RegGetStr(L"DavUser");
    job->dav.pass = RegGetStr(L"DavPass");
    job->dav.bearer = RegGetStr(L"DavBearer");
    tip(L"Searching " + job->dav.url + L" in the background…");
    Net477RunAsync(job);
}

// -------------------------------------------------------- central index cmd
static bool Idx477ProviderLocal(const std::wstring& query, std::vector<UltraRow>& out) {
    UltraSearchOpts opts;
    UltraResult r = UltraSearchRun2(query, L"", opts, 0);
    out = std::move(r.rows);
    if (out.size() > 500) out.resize(500);
    return true;
}
static void IndexServer477Command(const std::wstring& argRaw) {
    std::wstring a = Trim(argRaw);
    std::wstring low = Lower(a);
    auto tip = [](const std::wstring& t) { TipShow(L"Central index", t, 0, false, nullptr, 0, nullptr); };
    if (low == L"on") {
        std::wstring token = RegGetStr(L"IndexServerToken");
        if (token.empty()) { tip(L"Set a token first: :indexserver token <secret> (required; LAN-only, plain HTTP)."); return; }
        int port = (int)RegGetDword(L"IndexServerPort", 8975);
        if (Idx477ServerStart(port, token, Idx477ProviderLocal)) {
            RegSetDword(L"IndexServerOn", 1);
            tip(L"Serving this PC's filename index on :" + std::to_wstring(port) +
                L" (token auth, private-IP only). Other StarDesktop: :indexserver remote <this-host> <token>.");
        } else tip(L"Could not start (port in use?).");
        return;
    }
    if (low == L"off") {
        Idx477ServerStop();
        RegSetDword(L"IndexServerOn", 0);
        tip(L"Index server off.");
        return;
    }
    if (low.rfind(L"token ", 0) == 0) {
        RegSetStr(L"IndexServerToken", Trim(a.substr(6)).c_str());
        tip(L"Server token saved (not shown). Restart with :indexserver off/on to apply.");
        return;
    }
    if (low.rfind(L"remote ", 0) == 0) {
        std::wstring rest = Trim(a.substr(7));
        if (Lower(rest) == L"off") {
            RegSetDword(L"IndexRemoteOn", 0);
            tip(L"Remote index merging OFF.");
            return;
        }
        std::vector<std::wstring> parts;
        size_t at = 0;
        while (at < rest.size()) {
            size_t sp = rest.find(L' ', at);
            if (sp == std::wstring::npos) sp = rest.size();
            if (sp > at) parts.push_back(rest.substr(at, sp - at));
            at = sp + 1;
        }
        if (parts.size() < 2) { tip(L"Usage: :indexserver remote <host> [port] <token> | remote off"); return; }
        RegSetStr(L"IndexRemoteHost", parts[0].c_str());
        if (parts.size() >= 3) {
            RegSetDword(L"IndexRemotePort", (DWORD)_wtoi(parts[1].c_str()));
            RegSetStr(L"IndexRemoteToken", parts[2].c_str());
        } else {
            RegSetDword(L"IndexRemotePort", 8975);
            RegSetStr(L"IndexRemoteToken", parts[1].c_str());
        }
        RegSetDword(L"IndexRemoteOn", 1);
        tip(L"Remote index " + parts[0] + L" will merge into UltraSearch name results (marked [host]).");
        return;
    }
    tip(std::wstring(L"Server ") + (Idx477ServerRunning() ? L"ON" : L"OFF") +
        L" · remote merge " + (RegGetDword(L"IndexRemoteOn", 0) ? L"ON (" + RegGetStr(L"IndexRemoteHost") + L")" : L"OFF") +
        L" · :indexserver on|off|token <secret>|remote <host> [port] <token>|remote off");
}
static void Index477MaybeAutostart() {
    if (RegGetDword(L"IndexServerOn", 0)) {
        std::wstring token = RegGetStr(L"IndexServerToken");
        if (!token.empty())
            Idx477ServerStart((int)RegGetDword(L"IndexServerPort", 8975), token, Idx477ProviderLocal);
    }
    if (RegGetDword(L"ContentIndexOn", 0)) Ci477StartIndexing();
}
