#pragma once
// ---- 4.70.0 Performance & Search 2.0 + UltraSearch / UltraFind Suite:
//      1. Dedicated Background Icon Worker Thread (WM_APP_ICONREADY — 0 ms UI-thread icon latency)
//      2. Reusable GDI Back-Buffer (BackBuf) & Idle Power-Saver Mode (:eco)
//      3. Prefix Frecency Memory (prefix_frecency.txt)
//      4. Built-In Performance Profiler & Bottleneck HUD (:perf / :latency) + Memory Compact
//      5. Windows 11 EcoQoS Process Throttler (:proclimit)
//      6. UltraSearch / UltraFind Visual Multi-Column MFT + Regex + Content-Grep Window (:ultrasearch / :ultrafind)

#include <regex>

// Forward decls to main.cpp helpers defined after line 8660
static void MftTriggerReindex();

// ============================================================================
// 1. Reusable GDI Back-Buffer (zero per-frame CreateCompatibleBitmap churn)
// ============================================================================
struct BackBuf {
    HDC dc = nullptr;
    HBITMAP bmp = nullptr;
    HGDIOBJ old = nullptr;
    int w = 0, h = 0;

    HDC Ensure(HDC refDc, int nw, int nh) {
        if (nw <= 0 || nh <= 0) return nullptr;
        if (dc && bmp && w == nw && h == nh) return dc;
        Release();
        dc = CreateCompatibleDC(refDc);
        if (!dc) return nullptr;
        bmp = CreateCompatibleBitmap(refDc, nw, nh);
        if (!bmp) { DeleteDC(dc); dc = nullptr; return nullptr; }
        old = SelectObject(dc, bmp);
        w = nw; h = nh;
        return dc;
    }
    void Release() {
        if (dc) {
            if (old) { SelectObject(dc, old); old = nullptr; }
            if (bmp) { DeleteObject(bmp); bmp = nullptr; }
            DeleteDC(dc); dc = nullptr;
        }
        w = h = 0;
    }
    ~BackBuf() { Release(); }
};

// ============================================================================
// 2. Dedicated Background Icon Worker Thread (WM_APP_ICONREADY)
// ============================================================================
struct IconReadyPkg { std::wstring path; HICON icon; };
static CRITICAL_SECTION g_icWkCs;
static bool g_icWkInit = false;
static HANDLE g_icWkEvt = nullptr, g_icWkThread = nullptr;
static volatile LONG g_icWkQuit = 0;
static std::vector<std::wstring> g_icWkQueue;
static std::set<std::wstring> g_icWkQueued;

static DWORD WINAPI IconWorkerProc(LPVOID) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        WaitForSingleObject(g_icWkEvt, INFINITE);
        if (g_icWkQuit) break;
        for (;;) {
            std::wstring path;
            EnterCriticalSection(&g_icWkCs);
            if (!g_icWkQueue.empty()) { path = std::move(g_icWkQueue.back()); g_icWkQueue.pop_back(); }
            LeaveCriticalSection(&g_icWkCs);
            if (path.empty() || g_icWkQuit) break;
            HICON ic = nullptr;
            SHFILEINFOW sfi = {};
            if (SHGetFileInfoW(path.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON) && sfi.hIcon) {
                ic = sfi.hIcon;
            } else if (SHGetFileInfoW(path.c_str(), FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi),
                                      SHGFI_ICON | SHGFI_LARGEICON | SHGFI_USEFILEATTRIBUTES) && sfi.hIcon) {
                ic = sfi.hIcon;
            } else {
                ExtractIconExW(path.c_str(), 0, &ic, nullptr, 1);
            }
            if (ic && g_menuWnd && IsWindow(g_menuWnd)) {
                auto* pkg = new IconReadyPkg{ path, ic };
                if (!PostMessageW(g_menuWnd, WM_APP_ICONREADY, 0, (LPARAM)pkg)) {
                    DestroyIcon(ic); delete pkg;
                }
            } else if (ic) {
                DestroyIcon(ic);
            }
        }
    }
    CoUninitialize();
    return 0;
}

static void IconWorkerStart() {
    if (!g_icWkInit) { InitializeCriticalSection(&g_icWkCs); g_icWkInit = true; }
    if (g_icWkThread) return;
    InterlockedExchange(&g_icWkQuit, 0);
    g_icWkEvt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (g_icWkEvt) g_icWkThread = CreateThread(nullptr, 0, IconWorkerProc, nullptr, 0, nullptr);
}

static void IconWorkerEnqueue(const std::wstring& path) {
    if (path.empty()) return;
    IconWorkerStart();
    std::wstring key = Lower(path);
    EnterCriticalSection(&g_icWkCs);
    if (g_icWkQueued.insert(key).second) {
        if (g_icWkQueue.size() > 64) g_icWkQueue.erase(g_icWkQueue.begin());
        g_icWkQueue.push_back(path);
    }
    LeaveCriticalSection(&g_icWkCs);
    if (g_icWkEvt) SetEvent(g_icWkEvt);
}

static void IconWorkerStop() {
    InterlockedExchange(&g_icWkQuit, 1);
    if (g_icWkEvt) SetEvent(g_icWkEvt);
    if (g_icWkThread) { WaitForSingleObject(g_icWkThread, 1000); CloseHandle(g_icWkThread); g_icWkThread = nullptr; }
    if (g_icWkEvt) { CloseHandle(g_icWkEvt); g_icWkEvt = nullptr; }
}

// ============================================================================
// 3. Idle Power-Saver Mode (:eco)
// ============================================================================
static bool g_ecoIdle = true;

static bool EcoIsSystemIdle() {
    if (!g_ecoIdle) return false;
    LASTINPUTINFO lii = { sizeof(lii) };
    if (GetLastInputInfo(&lii) && (GetTickCount() - lii.dwTime) >= 60000u) return true;
    SYSTEM_POWER_STATUS sps = {};
    if (GetSystemPowerStatus(&sps) && sps.ACLineStatus == 0 && sps.BatteryLifePercent <= 30) return true;
    return false;
}

// ============================================================================
// 4. Prefix Frecency Memory (learns "ch" -> Chrome, "st" -> StarDesktop)
// ============================================================================
static std::unordered_map<std::wstring, std::wstring> g_prefixPref;
static bool g_prefixPrefLoaded = false;

static std::wstring PrefixPrefPath() {
    wchar_t la[MAX_PATH] = {};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH)) return L"";
    std::wstring d = std::wstring(la) + L"\\StarDesktop";
    CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\prefix_frecency.txt";
}

static void PrefixPrefLoad() {
    if (g_prefixPrefLoaded) return;
    g_prefixPrefLoaded = true;
    std::wstring p = PrefixPrefPath();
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
                size_t tb = ln.find('\t');
                if (tb != std::string::npos) {
                    std::wstring k = Lower(Trim(StFromUtf8(ln.substr(0, tb))));
                    std::wstring v = Lower(Trim(StFromUtf8(ln.substr(tb + 1))));
                    if (!k.empty() && !v.empty()) g_prefixPref[k] = v;
                }
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
        }
    }
    CloseHandle(f);
}

static void PrefixPrefSave() {
    std::wstring p = PrefixPrefPath(); if (p.empty()) return;
    std::string out;
    size_t n = 0;
    for (const auto& kv : g_prefixPref) {
        out += StToUtf8(kv.first) + "\t" + StToUtf8(kv.second) + "\n";
        if (++n >= 400) break;
    }
    HANDLE f = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) { DWORD bw = 0; WriteFile(f, out.data(), (DWORD)out.size(), &bw, nullptr); CloseHandle(f); }
}

static void PrefixPrefRecord(const std::wstring& query, const std::wstring& targetKey) {
    PrefixPrefLoad();
    std::wstring q = Lower(Trim(query)), t = Lower(Trim(targetKey));
    if (q.empty() || q.size() > 16 || t.empty() || q[0] == L':' || q[0] == L'>' || q[0] == L'=' || q[0] == L'?') return;
    g_prefixPref[q] = t;
    if (q.size() >= 2) g_prefixPref[q.substr(0, 2)] = t;
    PrefixPrefSave();
}

static std::wstring PrefixPrefLookup(const std::wstring& query) {
    PrefixPrefLoad();
    auto it = g_prefixPref.find(Lower(Trim(query)));
    return it == g_prefixPref.end() ? L"" : it->second;
}

// ============================================================================
// 5. Windows 11 EcoQoS Process Efficiency Throttler (:proclimit)
// ============================================================================
struct SdProcThrottleState { ULONG Version; ULONG ControlMask; ULONG StateMask; };

static bool ProcSetEfficiencyMode(DWORD pid, bool enable) {
    if (pid <= 4) return false;
    HANDLE h = OpenProcess(PROCESS_SET_INFORMATION, FALSE, pid);
    if (!h) return false;
    bool ok = false;
    typedef BOOL (WINAPI *PFN_SetProcInfo)(HANDLE, int, LPVOID, DWORD);
    auto pSet = (PFN_SetProcInfo)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetProcessInformation");
    if (pSet) {
        SdProcThrottleState st = { 1, 1, enable ? 1u : 0u }; // PROCESS_POWER_THROTTLING_EXECUTION_SPEED
        if (pSet(h, 4 /* ProcessPowerThrottling */, &st, sizeof(st))) ok = true;
    }
    if (SetPriorityClass(h, enable ? BELOW_NORMAL_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS)) ok = true;
    CloseHandle(h);
    return ok;
}

static int ProcThrottleByNameOrPid(const std::wstring& target, bool enable) {
    std::wstring t = Lower(Trim(target));
    if (t.empty()) return 0;
    DWORD numPid = (DWORD)_wtoi(t.c_str());
    if (numPid > 4 && std::to_wstring(numPid) == t) return ProcSetEfficiencyMode(numPid, enable) ? 1 : 0;
    int hit = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe = { sizeof(pe) };
        DWORD me = GetCurrentProcessId();
        if (Process32FirstW(snap, &pe)) do {
            if (pe.th32ProcessID <= 4 || pe.th32ProcessID == me) continue;
            if (Lower(pe.szExeFile).find(t) != std::wstring::npos) {
                if (ProcSetEfficiencyMode(pe.th32ProcessID, enable)) ++hit;
            }
        } while (Process32NextW(snap, &pe));
        CloseHandle(snap);
    }
    return hit;
}

// ============================================================================
// 6. Built-In Performance Profiler & Bottleneck HUD (:perf / :latency)
// ============================================================================
struct PerfSnapshot {
    SIZE_T workingSetKB = 0;
    DWORD gdiHandles = 0, userHandles = 0;
    size_t mftEntries = 0, iconCacheCount = 0;
    DWORD mftBuildMs = 0, lastSearchMs = 0, lastPaintUs = 0;
    bool fromCache = false, ecoIdle = true;
};

static PerfSnapshot PerfReadSnapshot() {
    PerfSnapshot ps = {};
    struct PmCounters { DWORD cb; DWORD PageFaultCount; SIZE_T PeakWorkingSetSize; SIZE_T WorkingSetSize; SIZE_T QuotaPeakPagedPoolUsage; SIZE_T QuotaPagedPoolUsage; SIZE_T QuotaPeakNonPagedPoolUsage; SIZE_T QuotaNonPagedPoolUsage; SIZE_T PagefileUsage; SIZE_T PeakPagefileUsage; };
    typedef BOOL (WINAPI *PFN_GetMem)(HANDLE, PmCounters*, DWORD);
    auto pMem = (PFN_GetMem)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "K32GetProcessMemoryInfo");
    if (!pMem) {
        HMODULE pm = LoadLibraryW(L"psapi.dll");
        if (pm) pMem = (PFN_GetMem)GetProcAddress(pm, "GetProcessMemoryInfo");
    }
    if (pMem) {
        PmCounters mc = { sizeof(mc) };
        if (pMem(GetCurrentProcess(), &mc, sizeof(mc))) ps.workingSetKB = mc.WorkingSetSize / 1024;
    }
    ps.gdiHandles = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    ps.userHandles = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
    ps.mftEntries = g_mftTotalCount;
    ps.iconCacheCount = g_iconCache.size();
    ps.mftBuildMs = g_mftBuildMs;
    ps.lastSearchMs = g_lastSearchMs;
    ps.lastPaintUs = g_lastPaintUs;
    ps.fromCache = g_mftFromCache;
    ps.ecoIdle = g_ecoIdle;
    return ps;
}

static SIZE_T PerfCompactMemory() {
    auto before = PerfReadSnapshot();
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
    auto after = PerfReadSnapshot();
    return before.workingSetKB > after.workingSetKB ? (before.workingSetKB - after.workingSetKB) : 0;
}

static const wchar_t* CLS_PERFHUD = L"StarDesktopPerfHud";
static HWND g_perfWnd = nullptr;
static bool g_perfDrag = false;
static POINT g_perfDragPt = { 0, 0 };

static LRESULT CALLBACK PerfHudProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_TIMER: if (w == 1) InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_KEYDOWN: if (w == VK_ESCAPE) { DestroyWindow(h); return 0; } return 0;
    case WM_LBUTTONDOWN: {
        int mx = (short)LOWORD(l), my = (short)HIWORD(l);
        RECT rc; GetClientRect(h, &rc);
        if (my < 34) {
            if (mx >= rc.right - 30) { DestroyWindow(h); return 0; }
            g_perfDrag = true; g_perfDragPt = { mx, my }; SetCapture(h);
            return 0;
        }
        if (my >= rc.bottom - 38) {
            int bw = (rc.right - 30) / 2;
            if (mx < 12 + bw) {
                SIZE_T freed = PerfCompactMemory();
                TipShow(L"Memory compacted", L"Trimmed working set (" + std::to_wstring(freed) + L" KB released).", 0, false, nullptr, 0, nullptr);
                InvalidateRect(h, nullptr, FALSE);
            } else {
                DeleteFileW(MftCacheFilePath().c_str());
                MftTriggerReindex();
                TipShow(L"Rebuilding MFT cache", L"Refreshing full NTFS MFT index and disk cache...", 0, false, nullptr, 0, nullptr);
            }
            return 0;
        }
        return 0; }
    case WM_MOUSEMOVE:
        if (g_perfDrag && (w & MK_LBUTTON)) {
            POINT sp; GetCursorPos(&sp);
            SetWindowPos(h, HWND_TOPMOST, sp.x - g_perfDragPt.x, sp.y - g_perfDragPt.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return 0;
    case WM_LBUTTONUP: if (g_perfDrag) { g_perfDrag = false; ReleaseCapture(); } return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        {
            Graphics g(mem); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
            FillRectC(g, C_PANEL, 0, 0, rc.right, rc.bottom);
            FillRectC(g, C_ACCENT, 0, 0, rc.right, 3);
            Pen bp(ToColor(C_BORDER), 1.f); g.DrawRectangle(&bp, 0, 0, rc.right - 1, rc.bottom - 1);
            DrawTextC(g, L"StarDesktop Performance Profiler", C_TEXT, RectF(14.f, 8.f, (REAL)rc.right - 46.f, 22.f), 10.f, true);
            DrawTextC(g, L"\u2715", C_MUTED, RectF((REAL)(rc.right - 28), 6.f, 22.f, 22.f), 10.f, false, StringAlignmentCenter);
            auto st = PerfReadSnapshot();
            std::wstring rows[7][2] = {
                { L"Last Search Latency", std::to_wstring(st.lastSearchMs) + L" ms (64-bit bloom + top-K)" },
                { L"Menu Frame Paint",    std::to_wstring(st.lastPaintUs) + L" us (reusable back-buffer)" },
                { L"MFT Index Entries",   std::to_wstring(st.mftEntries) + (st.fromCache ? L" (disk cache)" : L" (live)") },
                { L"Index Load Time",     std::to_wstring(st.mftBuildMs) + L" ms" },
                { L"Working Set RAM",     std::to_wstring(st.workingSetKB / 1024) + L"." + std::to_wstring((st.workingSetKB % 1024) / 102) + L" MB" },
                { L"GDI / USER Handles",  std::to_wstring(st.gdiHandles) + L" GDI  ·  " + std::to_wstring(st.userHandles) + L" USER" },
                { L"Icon Cache / Eco",    std::to_wstring(st.iconCacheCount) + L" icons  ·  Eco Idle: " + (st.ecoIdle ? L"ON" : L"OFF") }
            };
            for (int i = 0; i < 7; ++i) {
                int ry = 40 + i * 26;
                FillRectC(g, (i & 1) ? C_CONTROL : C_BG, 10, ry, rc.right - 20, 23);
                DrawTextC(g, rows[i][0], C_MUTED, RectF(16.f, (REAL)ry + 3.f, 150.f, 18.f), 8.5f, true);
                DrawTextC(g, rows[i][1], C_TEXT,  RectF(170.f, (REAL)ry + 3.f, (REAL)rc.right - 186.f, 18.f), 8.5f, false, StringAlignmentFar);
            }
            int bw = (rc.right - 30) / 2, by = rc.bottom - 34;
            FillRectC(g, C_ACCENT, 12, by, bw, 26);
            DrawTextC(g, L"Compact RAM", RGB(16, 20, 28), RectF(12.f, (REAL)by, (REAL)bw, 26.f), 8.5f, true, StringAlignmentCenter);
            FillRectC(g, C_CONTROL, 18 + bw, by, bw, 26);
            DrawTextC(g, L"Rebuild MFT Cache", C_TEXT, RectF((REAL)(18 + bw), (REAL)by, (REAL)bw, 26.f), 8.5f, true, StringAlignmentCenter);
        }
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps); return 0; }
    case WM_NCDESTROY: KillTimer(h, 1); g_perfWnd = nullptr; g_perfDrag = false; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void ShowPerfHud() {
    if (g_perfWnd && IsWindow(g_perfWnd)) { DestroyWindow(g_perfWnd); return; }
    WNDCLASSEXW wc = { sizeof(wc), 0, PerfHudProc, 0, 0, g_inst, nullptr, LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, CLS_PERFHUD, nullptr };
    RegisterClassExW(&wc);
    int w = 410, h = 272;
    g_perfWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_PERFHUD, L"Performance Profiler", WS_POPUP | WS_VISIBLE,
                                g_scrW - w - 20, 56, w, h, nullptr, nullptr, g_inst, nullptr);
    if (g_perfWnd) { DWORD pref = 2; DwmSetWindowAttribute(g_perfWnd, 33, &pref, sizeof(pref)); SetTimer(g_perfWnd, 1, 1000, nullptr); ForceForeground(g_perfWnd); }
}

// ============================================================================
// 7. UltraSearch & UltraFind — Multi-Column NTFS MFT + Regex + Content Grep
// ============================================================================
struct UltraRow {
    std::wstring name, dir, fullPath, ext, snippet;
    ULONGLONG size = 0;
    ULONGLONG mtime = 0;
    bool isDir = false;
    bool statLoaded = false;
    int matchLine = 0;
};

static bool UltraRegexMatch(const std::wstring& pattern, const std::wstring& text) {
    try {
        std::wregex re(pattern, std::regex_constants::icase | std::regex_constants::ECMAScript);
        return std::regex_search(text, re);
    } catch (...) {
        return false;
    }
}

// Fast text/code/log content grep supporting UTF-8/ASCII and UTF-16LE with line number + snippet extraction
static bool UltraFindGrepFile(const std::wstring& path, const std::wstring& needle, int& outLine, std::wstring& outSnippet) {
    outLine = 0; outSnippet.clear();
    if (needle.empty()) return true;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER li = {};
    if (!GetFileSizeEx(f, &li) || li.QuadPart <= 0 || li.QuadPart > 4 * 1024 * 1024) { CloseHandle(f); return false; }
    std::string raw((size_t)li.QuadPart, '\0'); DWORD rd = 0;
    bool ok = ReadFile(f, &raw[0], (DWORD)raw.size(), &rd, nullptr) && rd > 0;
    CloseHandle(f);
    if (!ok) return false;
    raw.resize(rd);
    std::wstring text;
    if (rd >= 2 && (BYTE)raw[0] == 0xFF && (BYTE)raw[1] == 0xFE) {
        size_t wn = (rd - 2) / 2;
        text.assign((const wchar_t*)(raw.data() + 2), wn);
    } else {
        size_t chk = imin((size_t)rd, (size_t)512);
        for (size_t i = 0; i < chk; ++i) if (raw[i] == '\0') return false; // binary file
        text = StFromUtf8(raw);
    }
    std::wstring loText = Lower(text), loNeedle = Lower(needle);
    size_t hit = loText.find(loNeedle);
    if (hit == std::wstring::npos) return false;
    int line = 1;
    for (size_t i = 0; i < hit; ++i) if (text[i] == L'\n') ++line;
    size_t ls = text.rfind(L'\n', hit);
    ls = (ls == std::wstring::npos) ? 0 : ls + 1;
    size_t le = text.find(L'\n', hit);
    if (le == std::wstring::npos) le = text.size();
    std::wstring sn = Trim(text.substr(ls, imin(le - ls, (size_t)160)));
    outLine = line;
    outSnippet = sn;
    return true;
}

static bool UltraFilterExtGroup(int chip, const std::wstring& extLower, bool isDir) {
    if (chip == 0) return true; // All
    if (chip == 8) return isDir; // Folders
    if (isDir) return false;
    static const wchar_t* kDocs[] = { L"pdf", L"doc", L"docx", L"xls", L"xlsx", L"ppt", L"pptx", L"txt", L"md", L"rtf", L"csv" };
    static const wchar_t* kImgs[] = { L"png", L"jpg", L"jpeg", L"gif", L"bmp", L"webp", L"svg", L"ico", L"tif", L"tiff", L"heic" };
    static const wchar_t* kVids[] = { L"mp4", L"mkv", L"avi", L"mov", L"wmv", L"webm", L"flv", L"m4v" };
    static const wchar_t* kAud[]  = { L"mp3", L"wav", L"flac", L"aac", L"ogg", L"m4a", L"wma", L"opus" };
    static const wchar_t* kCode[] = { L"cpp", L"c", L"h", L"hpp", L"py", L"js", L"ts", L"tsx", L"json", L"xml", L"html", L"css", L"rs", L"go", L"java", L"cs", L"ps1", L"bat", L"sh", L"ini", L"yaml", L"yml", L"sql" };
    static const wchar_t* kArc[]  = { L"zip", L"rar", L"7z", L"tar", L"gz", L"xz", L"iso", L"cab" };
    static const wchar_t* kApp[]  = { L"exe", L"msi", L"lnk", L"bat", L"cmd", L"com", L"appx" };
    auto inList = [&](const wchar_t* const* arr, size_t n) {
        for (size_t i = 0; i < n; ++i) if (extLower == arr[i]) return true;
        return false;
    };
    if (chip == 1) return inList(kDocs, _countof(kDocs));
    if (chip == 2) return inList(kImgs, _countof(kImgs));
    if (chip == 3) return inList(kVids, _countof(kVids));
    if (chip == 4) return inList(kAud,  _countof(kAud));
    if (chip == 5) return inList(kCode, _countof(kCode));
    if (chip == 6) return inList(kArc,  _countof(kArc));
    if (chip == 7) return inList(kApp,  _countof(kApp));
    return true;
}

static std::wstring UltraFmtFileTime(ULONGLONG ft64) {
    if (!ft64) return L"-";
    FILETIME ft = { (DWORD)(ft64 & 0xFFFFFFFFu), (DWORD)(ft64 >> 32) };
    SYSTEMTIME ut = {}, lt = {};
    if (!FileTimeToSystemTime(&ft, &ut) || !SystemTimeToTzSpecificLocalTime(nullptr, &ut, &lt)) return L"-";
    wchar_t b[32]; swprintf_s(b, L"%04d-%02d-%02d %02d:%02d", lt.wYear, lt.wMonth, lt.wDay, lt.wHour, lt.wMinute);
    return b;
}

static volatile LONG g_usLatestGen = 0;

static std::vector<UltraRow> UltraSearchRun(const std::wstring& nameQ, const std::wstring& contentQ,
                                            int chip, wchar_t driveFilter, bool useRegex, DWORD& outMs, int cancelGen = 0) {
    ULONGLONG t0 = GetTickCount64();
    std::vector<UltraRow> out;
    auto cancelled = [&]() -> bool {
        return cancelGen != 0 && InterlockedCompareExchange(&g_usLatestGen, 0, 0) != cancelGen;
    };
    std::wstring nq = Trim(nameQ), cq = Trim(contentQ);
    std::wstring nql = Lower(nq);
    bool wantLarge = (chip == 9);
    bool wantToday = (chip == 10);
    ULONGLONG todayStart = wantToday ? MftLocalDayStart(0, 0) : 0;
    const size_t kCap = cq.empty() ? 250 : 120;
    uint64_t qSig = (!useRegex && !nql.empty() && nql.find(L'*') == std::wstring::npos && nql.find(L'?') == std::wstring::npos)
                    ? MftBloomSig(nql.c_str(), nql.size()) : 0;

    MftEnsureCs();
    EnterCriticalSection(&g_mftCs);
    ULONGLONG budget = cq.empty() ? 220ULL : 1200ULL;
    bool stop = false;
    for (const auto& vol : g_mftVols) {
        if (stop || cancelled()) break;
        if (driveFilter && towupper(vol.letter) != towupper(driveFilter)) continue;
        const wchar_t* lpool = vol.lowerPool.c_str();
        for (size_t ei = 0; ei < vol.entries.size(); ++ei) {
            if ((ei & 4095) == 0 && (cancelled() || (GetTickCount64() - t0) >= budget)) { stop = true; break; }
            const MftEntry& e = vol.entries[ei];
            if (e.deleted || e.parentIdx == -2) continue;
            if (qSig && (e.sig & qSig) != qSig) continue;
            const wchar_t* nm = lpool + e.lowerOff;
            // Extension check
            std::wstring ext;
            if (!e.isDir) {
                for (size_t k = e.nameLen; k > 0; --k) if (nm[k - 1] == L'.') { ext.assign(nm + k, e.nameLen - k); break; }
            }
            if (chip >= 1 && chip <= 8 && !UltraFilterExtGroup(chip, ext, e.isDir != 0)) continue;
            if ((wantLarge || !cq.empty()) && e.isDir) continue;
            if (!nql.empty()) {
                if (useRegex) { if (!UltraRegexMatch(nq, std::wstring(nm, e.nameLen))) continue; }
                else if (nql.find(L'*') != std::wstring::npos || nql.find(L'?') != std::wstring::npos) {
                    if (!MftWildMatch(nql.c_str(), nm)) continue;
                } else {
                    if (!wcsstr(nm, nql.c_str())) continue;
                }
            }
            std::wstring fp;
            if (!MftBuildPath(vol, (int32_t)ei, fp)) continue;
            UltraRow row;
            row.fullPath = fp;
            row.name = FileNameOf(fp);
            row.dir = DirOf(fp);
            row.ext = e.isDir ? L"<DIR>" : ext;
            row.isDir = (e.isDir != 0);
            if (wantLarge || wantToday || !cq.empty() || out.size() < 80) {
                WIN32_FILE_ATTRIBUTE_DATA fa = {};
                if (GetFileAttributesExW(fp.c_str(), GetFileExInfoStandard, &fa)) {
                    row.size = ((ULONGLONG)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
                    row.mtime = ((ULONGLONG)fa.ftLastWriteTime.dwHighDateTime << 32) | fa.ftLastWriteTime.dwLowDateTime;
                    row.statLoaded = true;
                }
            }
            if (wantLarge && (!row.statLoaded || row.size < 50ULL * 1024 * 1024)) continue;
            if (wantToday && (!row.statLoaded || row.mtime < todayStart)) continue;
            if (!cq.empty()) {
                if (!UltraFindGrepFile(fp, cq, row.matchLine, row.snippet)) continue;
            }
            out.push_back(std::move(row));
            if (out.size() >= kCap) { stop = true; break; }
        }
    }
    LeaveCriticalSection(&g_mftCs);
    outMs = (DWORD)(GetTickCount64() - t0);
    return out;
}

static std::wstring UltraExportCsv(const std::vector<UltraRow>& rows) {
    std::wstring dst = HomeDirW() + L"\\Desktop\\UltraSearch-Export-" + std::to_wstring(GetTickCount64() % 100000) + L".csv";
    std::string csv = "Name,Folder,SizeBytes,Modified,Type,MatchLine,Snippet\n";
    auto esc = [](const std::wstring& s) {
        std::string u = StToUtf8(s), o = "\"";
        for (char c : u) { if (c == '"') o += "\"\""; else if (c != '\r' && c != '\n') o.push_back(c); }
        return o + "\"";
    };
    for (const auto& r : rows) {
        csv += esc(r.name) + "," + esc(r.dir) + "," + std::to_string(r.size) + "," +
               esc(UltraFmtFileTime(r.mtime)) + "," + esc(r.ext) + "," + std::to_string(r.matchLine) + "," + esc(r.snippet) + "\n";
    }
    HANDLE f = CreateFileW(dst.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return L"";
    DWORD bw = 0; WriteFile(f, csv.data(), (DWORD)csv.size(), &bw, nullptr); CloseHandle(f);
    return dst;
}

static const wchar_t* CLS_ULTRASEARCH = L"StarDesktopUltraSearch";
static HWND g_usWnd = nullptr, g_usNameEdit = nullptr, g_usContEdit = nullptr;
static HFONT g_usFont = nullptr;
static HBRUSH g_usBrush = nullptr;
static std::vector<UltraRow> g_usRows;
static int g_usChip = 0, g_usSel = 0, g_usScroll = 0, g_usSortCol = 0;
static bool g_usSortAsc = true, g_usRegex = false, g_usDrag = false;
static POINT g_usDragPt = { 0, 0 };
static wchar_t g_usDrive = 0; // 0 = All Drives
static DWORD g_usLastMs = 0;
static const wchar_t* kUsChips[11] = { L"All", L"Docs", L"Images", L"Video", L"Audio", L"Code", L"Archives", L"Apps", L"Folders", L">50MB", L"Today" };

static void UltraSortRows() {
    std::stable_sort(g_usRows.begin(), g_usRows.end(), [](const UltraRow& a, const UltraRow& b) {
        int c = 0;
        if (g_usSortCol == 0) c = _wcsicmp(a.name.c_str(), b.name.c_str());
        else if (g_usSortCol == 1) c = _wcsicmp(a.dir.c_str(), b.dir.c_str());
        else if (g_usSortCol == 2) c = (a.size < b.size) ? -1 : (a.size > b.size ? 1 : 0);
        else if (g_usSortCol == 3) c = (a.mtime < b.mtime) ? -1 : (a.mtime > b.mtime ? 1 : 0);
        else c = _wcsicmp(a.ext.c_str(), b.ext.c_str());
        return g_usSortAsc ? (c < 0) : (c > 0);
    });
}

struct UltraJob {
    int gen;
    std::wstring nameQ, contentQ;
    int chip;
    wchar_t drive;
    bool useRegex;
};
struct UltraDone {
    int gen;
    DWORD ms;
    std::vector<UltraRow> rows;
};
static bool g_usBusy = false;

static DWORD WINAPI UltraWorkerProc(LPVOID p) {
    UltraJob* job = (UltraJob*)p;
    if (!job) return 0;
    if (InterlockedCompareExchange(&g_usLatestGen, 0, 0) == job->gen) {
        auto* done = new UltraDone();
        done->gen = job->gen;
        done->rows = UltraSearchRun(job->nameQ, job->contentQ, job->chip, job->drive, job->useRegex, done->ms, job->gen);
        HWND w = g_usWnd;
        if (!w || !IsWindow(w) || InterlockedCompareExchange(&g_usLatestGen, 0, 0) != job->gen ||
            !PostMessageW(w, WM_APP_ULTRASEARCH, 0, (LPARAM)done)) {
            delete done;
        }
    }
    delete job;
    return 0;
}

static void UltraRunQueryNow() {
    if (!g_usWnd) return;
    wchar_t nb[256] = {}, cb[256] = {};
    if (g_usNameEdit) GetWindowTextW(g_usNameEdit, nb, 256);
    if (g_usContEdit) GetWindowTextW(g_usContEdit, cb, 256);
    int gen = (int)InterlockedIncrement(&g_usLatestGen);
    g_usBusy = true;
    auto* job = new UltraJob{ gen, nb, cb, g_usChip, g_usDrive, g_usRegex };
    HANDLE th = CreateThread(nullptr, 0, UltraWorkerProc, job, 0, nullptr);
    if (th) CloseHandle(th);
    else { delete job; g_usBusy = false; }
    InvalidateRect(g_usWnd, nullptr, FALSE);
}

static WNDPROC g_usEditOrig = nullptr;
static LRESULT CALLBACK UltraEditSubProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN) {
        if (w == VK_ESCAPE) { DestroyWindow(GetParent(h)); return 0; }
        if (w == VK_RETURN) {
            if (g_usSel >= 0 && g_usSel < (int)g_usRows.size())
                ShellExecuteW(nullptr, L"open", g_usRows[(size_t)g_usSel].fullPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (w == VK_DOWN && !g_usRows.empty()) {
            g_usSel = imin((int)g_usRows.size() - 1, g_usSel + 1);
            if (g_usSel >= g_usScroll + 16) g_usScroll = g_usSel - 15;
            InvalidateRect(GetParent(h), nullptr, FALSE); return 0;
        }
        if (w == VK_UP && !g_usRows.empty()) {
            g_usSel = imax(0, g_usSel - 1);
            if (g_usSel < g_usScroll) g_usScroll = g_usSel;
            InvalidateRect(GetParent(h), nullptr, FALSE); return 0;
        }
    }
    return CallWindowProcW(g_usEditOrig, h, m, w, l);
}

static LRESULT CALLBACK UltraSearchProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_CREATE: {
        RECT rc; GetClientRect(h, &rc);
        g_usFont = CreateFontW(-MulDiv(10, g_dpiY, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        g_usBrush = CreateSolidBrush(C_CONTROL);
        g_usNameEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                       14, 42, 410, 26, h, (HMENU)201, g_inst, nullptr);
        g_usContEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                       438, 42, 260, 26, h, (HMENU)202, g_inst, nullptr);
        SendMessageW(g_usNameEdit, WM_SETFONT, (WPARAM)g_usFont, TRUE);
        SendMessageW(g_usContEdit, WM_SETFONT, (WPARAM)g_usFont, TRUE);
        SendMessageW(g_usNameEdit, 0x1501 /* EM_SETCUEBANNER */, TRUE, (LPARAM)L"UltraSearch: filename, wildcard (*), or regex...");
        SendMessageW(g_usContEdit, 0x1501 /* EM_SETCUEBANNER */, TRUE, (LPARAM)L"UltraFind: text inside files (optional)...");
        g_usEditOrig = (WNDPROC)SetWindowLongPtrW(g_usNameEdit, GWLP_WNDPROC, (LONG_PTR)UltraEditSubProc);
        SetWindowLongPtrW(g_usContEdit, GWLP_WNDPROC, (LONG_PTR)UltraEditSubProc);
        return 0; }
    case WM_CTLCOLOREDIT: {
        HDC d = (HDC)w; SetTextColor(d, C_TEXT); SetBkColor(d, C_CONTROL);
        return (LRESULT)g_usBrush; }
    case WM_COMMAND:
        if (HIWORD(w) == EN_CHANGE && ((HWND)l == g_usNameEdit || (HWND)l == g_usContEdit)) {
            SetTimer(h, 1, 90, nullptr);
        }
        return 0;
    case WM_TIMER:
        if (w == 1) { KillTimer(h, 1); UltraRunQueryNow(); }
        return 0;
    case WM_APP_ULTRASEARCH: {
        UltraDone* d = (UltraDone*)l;
        if (d) {
            if (d->gen == InterlockedCompareExchange(&g_usLatestGen, 0, 0)) {
                g_usBusy = false;
                g_usLastMs = d->ms;
                g_usRows.swap(d->rows);
                UltraSortRows();
                g_usSel = 0; g_usScroll = 0;
                InvalidateRect(h, nullptr, FALSE);
            }
            delete d;
        }
        return 0; }
    case WM_MOUSEWHEEL: {
        int d = (GET_WHEEL_DELTA_WPARAM(w) > 0) ? -3 : 3;
        g_usScroll = imax(0, imin(imax(0, (int)g_usRows.size() - 16), g_usScroll + d));
        InvalidateRect(h, nullptr, FALSE);
        return 0; }
    case WM_LBUTTONDBLCLK: {
        int my = (short)HIWORD(l);
        if (my >= 134 && g_usSel >= 0 && g_usSel < (int)g_usRows.size())
            ShellExecuteW(nullptr, L"open", g_usRows[(size_t)g_usSel].fullPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return 0; }
    case WM_RBUTTONUP: {
        int mx = (short)LOWORD(l), my = (short)HIWORD(l);
        if (my >= 134) {
            int row = g_usScroll + (my - 134) / 24;
            if (row >= 0 && row < (int)g_usRows.size()) {
                g_usSel = row; InvalidateRect(h, nullptr, FALSE);
                const std::wstring path = g_usRows[(size_t)row].fullPath;
                HMENU pm = CreatePopupMenu();
                AppendMenuW(pm, MF_STRING, 1, L"Open");
                AppendMenuW(pm, MF_STRING, 2, L"Open containing folder");
                AppendMenuW(pm, MF_STRING, 3, L"Copy full path");
                AppendMenuW(pm, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(pm, MF_STRING, 4, L"Send via StarDrop Radar");
                AppendMenuW(pm, MF_STRING, 5, L"Share via LAN QR");
                AppendMenuW(pm, MF_STRING, 6, L"Add to File Drop Shelf");
                AppendMenuW(pm, MF_STRING, 7, L"Shred file (3-pass)");
                POINT pt; GetCursorPos(&pt);
                int c = TrackPopupMenu(pm, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, h, nullptr);
                DestroyMenu(pm);
                if (c == 1) ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                else if (c == 2) ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + path + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
                else if (c == 3) CopyText(h, path);
                else if (c == 4) DropRadarOpenWithFiles({ path });
                else if (c == 5) ShareStartFile(path);
                else if (c == 6) ToggleDropShelf(path);
                else if (c == 7) { std::wstring err; bool ok = ShredFile3Pass(path, err); TipShow(ok ? L"Shredded" : L"Shred failed", ok ? FileNameOf(path) : err, 0, false, nullptr, 0, nullptr); UltraRunQueryNow(); }
            }
        }
        (void)mx; return 0; }
    case WM_LBUTTONDOWN: {
        int mx = (short)LOWORD(l), my = (short)HIWORD(l);
        RECT rc; GetClientRect(h, &rc);
        if (my < 34) {
            if (mx >= rc.right - 34) { DestroyWindow(h); return 0; }
            g_usDrag = true; g_usDragPt = { mx, my }; SetCapture(h);
            return 0;
        }
        // Top-right toolbar toggles: Regex, Drive cycle, Export CSV
        if (my >= 40 && my <= 70 && mx >= 710) {
            if (mx < 782) { g_usRegex = !g_usRegex; UltraRunQueryNow(); }
            else if (mx < 862) { g_usDrive = (g_usDrive == 0) ? L'C' : (g_usDrive == L'C' ? L'D' : 0); UltraRunQueryNow(); }
            else {
                std::wstring csv = UltraExportCsv(g_usRows);
                TipShow(csv.empty() ? L"Export failed" : L"UltraSearch CSV exported", csv.empty() ? L"Could not write CSV." : csv, 0, false, nullptr, 0, nullptr);
            }
            return 0;
        }
        // Filter chips row (y = 76..102)
        if (my >= 76 && my <= 104) {
            int cx = 14;
            for (int i = 0; i < 11; ++i) {
                int cw = (int)wcslen(kUsChips[i]) * 8 + 20;
                if (mx >= cx && mx < cx + cw) { g_usChip = i; UltraRunQueryNow(); return 0; }
                cx += cw + 6;
            }
        }
        // Sortable column headers (y = 108..132)
        if (my >= 108 && my < 134) {
            int col = (mx < 240) ? 0 : (mx < 510 ? 1 : (mx < 590 ? 2 : (mx < 715 ? 3 : 4)));
            if (g_usSortCol == col) g_usSortAsc = !g_usSortAsc; else { g_usSortCol = col; g_usSortAsc = true; }
            UltraSortRows(); InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        // Table rows (y >= 134)
        if (my >= 134 && my < rc.bottom - 30) {
            int row = g_usScroll + (my - 134) / 24;
            if (row >= 0 && row < (int)g_usRows.size()) { g_usSel = row; InvalidateRect(h, nullptr, FALSE); }
        }
        return 0; }
    case WM_MOUSEMOVE:
        if (g_usDrag && (w & MK_LBUTTON)) {
            POINT sp; GetCursorPos(&sp);
            SetWindowPos(h, HWND_TOPMOST, sp.x - g_usDragPt.x, sp.y - g_usDragPt.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return 0;
    case WM_LBUTTONUP: if (g_usDrag) { g_usDrag = false; ReleaseCapture(); } return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        {
            Graphics g(mem); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
            FillRectC(g, C_PANEL, 0, 0, rc.right, rc.bottom);
            FillRectC(g, C_ACCENT, 0, 0, rc.right, 3);
            Pen bp(ToColor(C_BORDER), 1.f); g.DrawRectangle(&bp, 0, 0, rc.right - 1, rc.bottom - 1);
            DrawTextC(g, L"UltraSearch & UltraFind  ·  Instant NTFS MFT + Content Grep", C_TEXT, RectF(14.f, 8.f, (REAL)rc.right - 56.f, 22.f), 10.5f, true);
            DrawTextC(g, L"\u2715", C_MUTED, RectF((REAL)(rc.right - 32), 6.f, 24.f, 22.f), 10.f, false, StringAlignmentCenter);
            // Toolbar buttons right of edit boxes
            FillRectC(g, g_usRegex ? C_ACCENT : C_CONTROL, 710, 42, 68, 26);
            DrawTextC(g, L"Regex", g_usRegex ? RGB(16, 20, 28) : C_TEXT, RectF(710.f, 42.f, 68.f, 26.f), 8.5f, true, StringAlignmentCenter);
            std::wstring dlbl = g_usDrive ? (std::wstring(L"Drive ") + g_usDrive + L":") : L"All Drives";
            FillRectC(g, C_CONTROL, 784, 42, 74, 26);
            DrawTextC(g, dlbl, C_TEXT, RectF(784.f, 42.f, 74.f, 26.f), 8.5f, true, StringAlignmentCenter);
            FillRectC(g, C_CONTROL, 864, 42, 82, 26);
            DrawTextC(g, L"Export CSV", C_TEXT, RectF(864.f, 42.f, 82.f, 26.f), 8.5f, true, StringAlignmentCenter);
            // Filter chips
            int cx = 14;
            for (int i = 0; i < 11; ++i) {
                int cw = (int)wcslen(kUsChips[i]) * 8 + 20;
                FillRectC(g, g_usChip == i ? C_ACCENT : C_CONTROL, cx, 78, cw, 22);
                DrawTextC(g, kUsChips[i], g_usChip == i ? RGB(16, 20, 28) : C_TEXT, RectF((REAL)cx, 78.f, (REAL)cw, 22.f), 8.f, true, StringAlignmentCenter);
                cx += cw + 6;
            }
            // Column headers
            FillRectC(g, C_BG, 10, 108, rc.right - 20, 24);
            const wchar_t* hdrs[5] = { L"Name", L"Folder Path", L"Size", L"Modified", L"Type" };
            int xs[5] = { 16, 244, 514, 594, 720 };
            for (int c = 0; c < 5; ++c) {
                std::wstring hl = hdrs[c];
                if (g_usSortCol == c) hl += g_usSortAsc ? L" \u25B4" : L" \u25BE";
                DrawTextC(g, hl, C_MUTED, RectF((REAL)xs[c], 111.f, 180.f, 18.f), 8.5f, true);
            }
            // Rows
            int tableW = 768;
            int maxVis = imax(1, (rc.bottom - 168) / 24);
            for (int i = 0; i < maxVis; ++i) {
                int idx = g_usScroll + i;
                if (idx >= (int)g_usRows.size()) break;
                const auto& r = g_usRows[(size_t)idx];
                int ry = 134 + i * 24;
                if (idx == g_usSel) FillRectC(g, C_HOVER, 10, ry, tableW - 10, 23);
                DrawTextC(g, r.name, C_TEXT, RectF(16.f, (REAL)ry + 3.f, 222.f, 18.f), 8.5f, idx == g_usSel);
                DrawTextC(g, r.dir, C_MUTED, RectF(244.f, (REAL)ry + 3.f, 264.f, 18.f), 8.f);
                DrawTextC(g, r.isDir ? L"<DIR>" : (r.statLoaded ? CleanFmtSize(r.size) : L""), C_MUTED, RectF(514.f, (REAL)ry + 3.f, 74.f, 18.f), 8.f);
                DrawTextC(g, UltraFmtFileTime(r.mtime), C_MUTED, RectF(594.f, (REAL)ry + 3.f, 120.f, 18.f), 8.f);
                DrawTextC(g, r.ext, C_ACCENT, RectF(720.f, (REAL)ry + 3.f, 46.f, 18.f), 8.f);
            }
            // Right-hand Preview & Match Snippet Pane
            int px = 774, pw = rc.right - px - 12, ph = rc.bottom - 168;
            FillRectC(g, C_CONTROL, px, 134, pw, ph);
            DrawTextC(g, L"Preview & Details", C_ACCENT, RectF((REAL)(px + 8), 140.f, (REAL)(pw - 16), 18.f), 8.5f, true);
            if (g_usSel >= 0 && g_usSel < (int)g_usRows.size()) {
                const auto& r = g_usRows[(size_t)g_usSel];
                std::wstring pv = r.name + L"\n" + r.dir + L"\n\nSize: " + (r.isDir ? L"Folder" : CleanFmtSize(r.size)) +
                                  L"\nModified: " + UltraFmtFileTime(r.mtime);
                if (!r.snippet.empty()) pv += L"\n\nMatch (Line " + std::to_wstring(r.matchLine) + L"):\n" + r.snippet;
                DrawTextC(g, pv, C_TEXT, RectF((REAL)(px + 8), 162.f, (REAL)(pw - 16), (REAL)(ph - 30)), 8.f, false, StringAlignmentNear, true);
            }
            // Footer status bar
            wchar_t sb[220];
            if (g_usBusy) {
                swprintf_s(sb, L"Searching MFT index (%zu items)...   |   Esc closes", g_mftTotalCount);
            } else {
                swprintf_s(sb, L"%zu results in %lu ms  ·  MFT index: %zu items   |   Double-click opens · Right-click actions · Esc closes",
                           g_usRows.size(), (unsigned long)g_usLastMs, g_mftTotalCount);
            }
            DrawTextC(g, sb, C_MUTED, RectF(14.f, (REAL)(rc.bottom - 24), (REAL)rc.right - 28.f, 18.f), 8.f);
        }
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps); return 0; }
    case WM_NCDESTROY:
        KillTimer(h, 1);
        if (g_usFont) { DeleteObject(g_usFont); g_usFont = nullptr; }
        if (g_usBrush) { DeleteObject(g_usBrush); g_usBrush = nullptr; }
        g_usNameEdit = g_usContEdit = nullptr; g_usWnd = nullptr; g_usDrag = false;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void OpenUltraSearch(const std::wstring& initName = L"", const std::wstring& initContent = L"") {
    if (g_usWnd && IsWindow(g_usWnd)) {
        if (!initName.empty() && g_usNameEdit) SetWindowTextW(g_usNameEdit, initName.c_str());
        if (!initContent.empty() && g_usContEdit) SetWindowTextW(g_usContEdit, initContent.c_str());
        UltraRunQueryNow();
        ForceForeground(g_usWnd);
        if (g_usNameEdit) SetFocus(g_usNameEdit);
        return;
    }
    WNDCLASSEXW wc = { sizeof(wc), CS_DBLCLKS, UltraSearchProc, 0, 0, g_inst, nullptr, LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, CLS_ULTRASEARCH, nullptr };
    RegisterClassExW(&wc);
    int w = imin(980, g_scrW - 40), h = imin(580, g_scrH - 80);
    g_usWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_ULTRASEARCH, L"UltraSearch & UltraFind",
                              WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, (g_scrW - w) / 2, (g_scrH - h) / 2, w, h, nullptr, nullptr, g_inst, nullptr);
    if (g_usWnd) {
        DWORD pref = 2; DwmSetWindowAttribute(g_usWnd, 33, &pref, sizeof(pref));
        if (!initName.empty() && g_usNameEdit) SetWindowTextW(g_usNameEdit, initName.c_str());
        if (!initContent.empty() && g_usContEdit) SetWindowTextW(g_usContEdit, initContent.c_str());
        UltraRunQueryNow();
        ForceForeground(g_usWnd);
        if (!initContent.empty() && g_usContEdit) SetFocus(g_usContEdit);
        else if (g_usNameEdit) SetFocus(g_usNameEdit);
    }
}
