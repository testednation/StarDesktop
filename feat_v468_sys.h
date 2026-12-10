#pragma once
// ---- 4.68.0 Category 4: Crash & Event Log Reader (:events), Scheduled Tasks Manager (:schtasks),
//                         Secure 3-Pass File Shredder & Empty-Folder Pruner (:shred, :prune),
//                         Instant Windows Tweaks (:tweaks)

// ============================================================================
// 4.1 Crash & Event Log Reader (:events) — lazy wevtapi.dll + Minidump scan
// ============================================================================
struct SysEventItem {
    std::wstring channel, source, eventId, timeStr, level;
};

static std::wstring XmlExtractAttr(const std::wstring& xml, const std::wstring& tag, const std::wstring& attr) {
    size_t p = xml.find(L"<" + tag);
    if (p == std::wstring::npos) return L"";
    size_t end = xml.find(L'>', p);
    if (end == std::wstring::npos) return L"";
    std::wstring seg = xml.substr(p, end - p);
    std::wstring key = attr + L"='";
    size_t a = seg.find(key);
    wchar_t q = L'\'';
    if (a == std::wstring::npos) { key = attr + L"=\""; a = seg.find(key); q = L'"'; }
    if (a == std::wstring::npos) return L"";
    a += key.size();
    size_t b = seg.find(q, a);
    return b == std::wstring::npos ? L"" : seg.substr(a, b - a);
}

static std::wstring XmlExtractElem(const std::wstring& xml, const std::wstring& tag) {
    size_t p = xml.find(L"<" + tag);
    if (p == std::wstring::npos) return L"";
    size_t gt = xml.find(L'>', p);
    if (gt == std::wstring::npos) return L"";
    size_t close = xml.find(L"</" + tag + L">", gt + 1);
    if (close == std::wstring::npos) return L"";
    return xml.substr(gt + 1, close - gt - 1);
}

static std::vector<SysEventItem> EventsReadRecent(int maxPerChannel = 6) {
    std::vector<SysEventItem> out;
    // 1. Scan BSOD Minidumps
    WIN32_FIND_DATAW fd = {};
    HANDLE fh = FindFirstFileW(L"C:\\Windows\\Minidump\\*.dmp", &fd);
    if (fh != INVALID_HANDLE_VALUE) {
        do {
            SYSTEMTIME st = {}, lt = {};
            FileTimeToSystemTime(&fd.ftLastWriteTime, &st);
            SystemTimeToTzSpecificLocalTime(nullptr, &st, &lt);
            wchar_t tb[48]; swprintf_s(tb, L"%04d-%02d-%02d %02d:%02d", lt.wYear, lt.wMonth, lt.wDay, lt.wHour, lt.wMinute);
            ULONGLONG fsz = ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            out.push_back({ L"Minidump", fd.cFileName, CleanFmtSize(fsz), tb, L"BSOD" });
        } while (FindNextFileW(fh, &fd) && out.size() < 4);
        FindClose(fh);
    }
    // 2. Lazy-load wevtapi.dll (WinPE safe)
    HMODULE mod = LoadLibraryW(L"wevtapi.dll");
    if (!mod) return out;
    typedef HANDLE (WINAPI *PFN_EvtQuery)(HANDLE, LPCWSTR, LPCWSTR, DWORD);
    typedef BOOL   (WINAPI *PFN_EvtNext)(HANDLE, DWORD, HANDLE*, DWORD, DWORD, PDWORD);
    typedef BOOL   (WINAPI *PFN_EvtRender)(HANDLE, HANDLE, DWORD, DWORD, PVOID, PDWORD, PDWORD);
    typedef BOOL   (WINAPI *PFN_EvtClose)(HANDLE);
    auto pQuery  = (PFN_EvtQuery)GetProcAddress(mod, "EvtQuery");
    auto pNext   = (PFN_EvtNext)GetProcAddress(mod, "EvtNext");
    auto pRender = (PFN_EvtRender)GetProcAddress(mod, "EvtRender");
    auto pClose  = (PFN_EvtClose)GetProcAddress(mod, "EvtClose");
    if (pQuery && pNext && pRender && pClose) {
        static const wchar_t* kChans[2] = { L"System", L"Application" };
        for (int c = 0; c < 2; ++c) {
            // EvtQueryChannelPath (1) | EvtQueryReverseDirection (0x200)
            HANDLE qh = pQuery(nullptr, kChans[c], L"*[System[(Level=1 or Level=2)]]", 0x201);
            if (!qh) continue;
            HANDLE evs[8] = {}; DWORD got = 0;
            if (pNext(qh, (DWORD)imin(8, maxPerChannel), evs, 1500, 0, &got)) {
                std::vector<wchar_t> xmlBuf(8192);
                for (DWORD i = 0; i < got; ++i) {
                    DWORD used = 0, props = 0;
                    if (pRender(nullptr, evs[i], 1 /* EvtRenderEventXml */, (DWORD)(xmlBuf.size() * sizeof(wchar_t)), xmlBuf.data(), &used, &props)) {
                        std::wstring xml(xmlBuf.data());
                        SysEventItem it;
                        it.channel = kChans[c];
                        it.source = XmlExtractAttr(xml, L"Provider", L"Name");
                        it.eventId = XmlExtractElem(xml, L"EventID");
                        it.timeStr = XmlExtractAttr(xml, L"TimeCreated", L"SystemTime");
                        if (it.timeStr.size() >= 19) it.timeStr = it.timeStr.substr(0, 10) + L" " + it.timeStr.substr(11, 8);
                        std::wstring lvl = XmlExtractElem(xml, L"Level");
                        it.level = (lvl == L"1") ? L"Critical" : L"Error";
                        if (!it.source.empty() || !it.eventId.empty()) out.push_back(std::move(it));
                    }
                    pClose(evs[i]);
                }
            }
            pClose(qh);
        }
    }
    FreeLibrary(mod);
    return out;
}

// ============================================================================
// 4.2 Scheduled Tasks Manager (:schtasks)
// ============================================================================
struct SchedTaskItem { std::wstring name, nextRun, status; };

static std::vector<std::wstring> ParseCsvRow(const std::wstring& line) {
    std::vector<std::wstring> cols;
    std::wstring cur; bool inQ = false;
    for (size_t i = 0; i < line.size(); ++i) {
        wchar_t c = line[i];
        if (c == L'"') {
            if (inQ && i + 1 < line.size() && line[i + 1] == L'"') { cur.push_back(L'"'); ++i; }
            else inQ = !inQ;
        } else if (c == L',' && !inQ) {
            cols.push_back(cur); cur.clear();
        } else cur.push_back(c);
    }
    cols.push_back(cur);
    return cols;
}

static std::vector<SchedTaskItem> SchtasksEnum(const std::wstring& filter = L"") {
    std::vector<SchedTaskItem> out;
    std::wstring fl = Lower(Trim(filter));
    SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return out;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = {}; si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = wr; si.hStdError = wr; si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = {};
    std::wstring cmd = L"schtasks.exe /Query /FO CSV /NH";
    std::string raw;
    if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(wr); wr = nullptr;
        char buf[4096]; DWORD br = 0;
        ULONGLONG t0 = GetTickCount64();
        while (ReadFile(rd, buf, sizeof(buf), &br, nullptr) && br > 0) {
            raw.append(buf, br);
            if (raw.size() > 512 * 1024 || GetTickCount64() - t0 > 4000) break;
        }
        WaitForSingleObject(pi.hProcess, 1000);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    if (wr) CloseHandle(wr);
    CloseHandle(rd);
    std::wstring wraw = StFromUtf8(raw);
    size_t pos = 0;
    while (pos < wraw.size()) {
        size_t nl = wraw.find(L'\n', pos);
        std::wstring ln = (nl == std::wstring::npos) ? wraw.substr(pos) : wraw.substr(pos, nl - pos);
        if (!ln.empty() && ln.back() == L'\r') ln.pop_back();
        if (!ln.empty()) {
            auto cols = ParseCsvRow(ln);
            if (cols.size() >= 3) {
                if (fl.empty() || Lower(cols[0]).find(fl) != std::wstring::npos || Lower(cols[2]).find(fl) != std::wstring::npos) {
                    out.push_back({ cols[0], cols[1], cols[2] });
                    if (out.size() >= 40) break;
                }
            }
        }
        if (nl == std::wstring::npos) break;
        pos = nl + 1;
    }
    return out;
}

static bool SchtaskAction(const std::wstring& taskName, const std::wstring& verb /* run|enable|disable */) {
    std::wstring args;
    if (verb == L"run") args = L"/Run /TN \"" + taskName + L"\"";
    else if (verb == L"enable") args = L"/Change /TN \"" + taskName + L"\" /ENABLE";
    else if (verb == L"disable") args = L"/Change /TN \"" + taskName + L"\" /DISABLE";
    else return false;
    SHELLEXECUTEINFOW sei = { sizeof(sei) };
    sei.lpFile = L"schtasks.exe";
    sei.lpParameters = args.c_str();
    sei.nShow = SW_HIDE;
    return ShellExecuteExW(&sei) != FALSE;
}

// ============================================================================
// 4.3 Secure 3-Pass File Shredder (:shred) & Empty-Folder Pruner (:prune)
// ============================================================================
static bool PathIsProtectedSystem(const std::wstring& path) {
    std::wstring lo = Lower(Trim(path));
    if (lo.size() <= 3) return true; // drive root
    if (lo.find(L"\\windows\\") != std::wstring::npos || lo == L"c:\\windows" ||
        lo.find(L"\\program files") != std::wstring::npos || lo.find(L"\\system32") != std::wstring::npos) return true;
    return false;
}

static bool ShredFile3Pass(const std::wstring& path, std::wstring& err) {
    if (PathIsProtectedSystem(path)) { err = L"Refused: protected system path."; return false; }
    DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) { err = L"File not found or is a directory."; return false; }
    if (attr & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(path.c_str(), attr & ~FILE_ATTRIBUTE_READONLY);
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_WRITE_THROUGH, nullptr);
    if (f == INVALID_HANDLE_VALUE) { err = L"File is in use or access denied."; return false; }
    LARGE_INTEGER li = {};
    if (GetFileSizeEx(f, &li) && li.QuadPart > 0) {
        std::vector<BYTE> buf(65536);
        uint32_t rng = (uint32_t)GetTickCount64() ^ 0xA5A55A5Au;
        for (int pass = 0; pass < 3; ++pass) {
            LARGE_INTEGER z = {}; SetFilePointerEx(f, z, nullptr, FILE_BEGIN);
            LONGLONG rem = li.QuadPart;
            while (rem > 0) {
                DWORD chunk = (DWORD)imin((LONGLONG)buf.size(), rem);
                if (pass == 0) memset(buf.data(), 0x00, chunk);
                else if (pass == 1) memset(buf.data(), 0xFF, chunk);
                else {
                    for (DWORD i = 0; i < chunk; ++i) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; buf[i] = (BYTE)(rng & 0xFF); }
                }
                DWORD bw = 0;
                if (!WriteFile(f, buf.data(), chunk, &bw, nullptr) || bw == 0) break;
                rem -= bw;
            }
            FlushFileBuffers(f);
        }
    }
    CloseHandle(f);
    std::wstring dir = DirOf(path);
    std::wstring tmp = (dir.empty() ? L"" : dir + L"\\") + L"~shred_" + std::to_wstring(GetTickCount64()) + L".tmp";
    std::wstring target = MoveFileW(path.c_str(), tmp.c_str()) ? tmp : path;
    if (!DeleteFileW(target.c_str())) { err = L"Could not unlink shredded file."; return false; }
    return true;
}

static int PruneEmptyFoldersRec(const std::wstring& dir, bool dryRun, int depth) {
    if (depth > 16 || PathIsProtectedSystem(dir)) return 0;
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int removed = 0;
    bool hasAnyEntry = false;
    std::vector<std::wstring> subdirs;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { hasAnyEntry = true; continue; }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) subdirs.push_back(dir + L"\\" + fd.cFileName);
        else hasAnyEntry = true;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    for (const auto& sd : subdirs) {
        int subRem = PruneEmptyFoldersRec(sd, dryRun, depth + 1);
        removed += subRem;
        // Check if sd itself is now empty
        WIN32_FIND_DATAW cfd = {};
        HANDLE ch = FindFirstFileW((sd + L"\\*").c_str(), &cfd);
        bool sdEmpty = true;
        if (ch != INVALID_HANDLE_VALUE) {
            do {
                if (wcscmp(cfd.cFileName, L".") != 0 && wcscmp(cfd.cFileName, L"..") != 0) { sdEmpty = false; break; }
            } while (FindNextFileW(ch, &cfd));
            FindClose(ch);
        }
        if (sdEmpty) {
            if (dryRun || RemoveDirectoryW(sd.c_str())) ++removed;
            else hasAnyEntry = true;
        } else {
            hasAnyEntry = true;
        }
    }
    (void)hasAnyEntry;
    return removed;
}

// ============================================================================
// 4.4 Instant Windows Tweaks (:tweaks)
// ============================================================================
struct WinTweakState {
    bool showExt = false;
    bool showHidden = false;
    bool appDark = true;
    bool sysDark = true;
    bool mouseAccel = false;
};

static DWORD RegReadCuDword(const wchar_t* sub, const wchar_t* val, DWORD defVal) {
    HKEY hk = nullptr; DWORD out = defVal, cb = sizeof(out), ty = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, sub, 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        RegQueryValueExW(hk, val, nullptr, &ty, (BYTE*)&out, &cb);
        RegCloseKey(hk);
    }
    return out;
}

static bool RegWriteCuDword(const wchar_t* sub, const wchar_t* val, DWORD v) {
    HKEY hk = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, sub, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hk, nullptr) != ERROR_SUCCESS) return false;
    bool ok = (RegSetValueExW(hk, val, 0, REG_DWORD, (const BYTE*)&v, sizeof(v)) == ERROR_SUCCESS);
    RegCloseKey(hk);
    return ok;
}

static WinTweakState TweaksRead() {
    WinTweakState s;
    static const wchar_t* kAdv = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";
    static const wchar_t* kPer = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
    s.showExt    = (RegReadCuDword(kAdv, L"HideFileExt", 1) == 0);
    s.showHidden = (RegReadCuDword(kAdv, L"Hidden", 2) == 1);
    s.appDark    = (RegReadCuDword(kPer, L"AppsUseLightTheme", 1) == 0);
    s.sysDark    = (RegReadCuDword(kPer, L"SystemUsesLightTheme", 1) == 0);
    int mp[3] = {};
    if (SystemParametersInfoW(SPI_GETMOUSE, 0, mp, 0)) s.mouseAccel = (mp[2] != 0);
    return s;
}

static std::wstring TweakToggle(const std::wstring& which) {
    static const wchar_t* kAdv = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";
    static const wchar_t* kPer = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
    auto s = TweaksRead();
    if (which == L"ext") {
        bool nv = !s.showExt;
        RegWriteCuDword(kAdv, L"HideFileExt", nv ? 0 : 1);
        SendNotifyMessageW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ShellState");
        return nv ? L"File extensions: SHOWN" : L"File extensions: HIDDEN";
    }
    if (which == L"hidden") {
        bool nv = !s.showHidden;
        RegWriteCuDword(kAdv, L"Hidden", nv ? 1 : 2);
        SendNotifyMessageW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ShellState");
        return nv ? L"Hidden files: SHOWN" : L"Hidden files: HIDDEN";
    }
    if (which == L"appdark") {
        bool nv = !s.appDark;
        RegWriteCuDword(kPer, L"AppsUseLightTheme", nv ? 0 : 1);
        SendNotifyMessageW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
        return nv ? L"Windows Apps theme: DARK" : L"Windows Apps theme: LIGHT";
    }
    if (which == L"sysdark") {
        bool nv = !s.sysDark;
        RegWriteCuDword(kPer, L"SystemUsesLightTheme", nv ? 0 : 1);
        SendNotifyMessageW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
        return nv ? L"Windows System theme: DARK" : L"Windows System theme: LIGHT";
    }
    if (which == L"mouseaccel") {
        int mp[3] = { 0, 0, 0 };
        SystemParametersInfoW(SPI_GETMOUSE, 0, mp, 0);
        bool nv = !s.mouseAccel;
        mp[0] = nv ? 6 : 0; mp[1] = nv ? 10 : 0; mp[2] = nv ? 1 : 0;
        SystemParametersInfoW(SPI_SETMOUSE, 0, mp, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
        return nv ? L"Mouse acceleration: ON" : L"Mouse acceleration: OFF (raw linear)";
    }
    if (which == L"godmode") {
        wchar_t la[MAX_PATH] = {}; GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH);
        std::wstring gm = std::wstring(la) + L"\\StarDesktop\\GodMode.{ED7BA470-8E54-465E-825C-99712043E01C}";
        CreateDirectoryW((std::wstring(la) + L"\\StarDesktop").c_str(), nullptr);
        CreateDirectoryW(gm.c_str(), nullptr);
        ShellExecuteW(nullptr, L"open", gm.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return L"Opened Windows God Mode control panel";
    }
    return L"";
}
