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
static void MftTriggerReindex(bool forceFull);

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
        FlickerNotePaint(h);
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        static BackBuf s_perfBb;   // 4.78.1: was CreateCompatibleBitmap per paint
        HDC mem = s_perfBb.Ensure(dc, rc.right, rc.bottom);
        if (!mem) { EndPaint(h, &ps); return 0; }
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
        BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left,
               ps.rcPaint.bottom - ps.rcPaint.top, mem, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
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
// UltraRow / boolean parser / content extraction live in feat_v475_search.h.
static bool UltraRegexMatch(const std::wstring& pattern, const std::wstring& text) {
    try {
        std::wregex re(pattern, std::regex_constants::icase | std::regex_constants::ECMAScript);
        return std::regex_search(text, re);
    } catch (...) {
        return false;
    }
}

// Back-compat wrapper (self-test + old callers): full 4.75.0 content search.
static bool UltraFindGrepFile(const std::wstring& path, const std::wstring& needle, int& outLine, std::wstring& outSnippet) {
    std::wstring where;
    return UltraGrepFileEx(path, needle, UltraGrepOpts(), outLine, outSnippet, where);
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
static void Ultra477MergeExtras(const std::wstring& nameQ, const std::wstring& cq,
                                std::vector<UltraRow>& matched);   // 4.77.0 integrate header

struct UltraSearchOpts {
    int chip = 0;
    std::set<wchar_t> drives;      // empty = all drives (multi-select)
    bool useRegex = false;
    bool caseSensitive = false;
    bool wholeWord = false;
    bool dupes = false;
};
struct UltraResult {
    std::vector<UltraRow> rows;
    size_t total = 0;              // matches found (before the display cap)
    bool truncated = false;        // candidate/content budget hit: total is a floor
    DWORD ms = 0;
};

// Pull filter tokens out of the name query: size:>10mb dm:today ext:pdf;docx
// drive:C,D attr:hidden|system|readonly|dir|file dup:name|date|content case:1 word:1
struct UltraQueryFilters {
    MftMetaFilter meta;
    std::vector<std::wstring> exts;
    std::set<wchar_t> drives;
    DWORD attrMask = 0, attrWant = 0;
    bool dupes = false, dupName = false, dupDate = false;
    bool caseSensitive = false, wholeWord = false;
    std::wstring rest;             // remaining boolean name query
};
static UltraQueryFilters UltraParseFilters(const std::wstring& q) {
    UltraQueryFilters f;
    size_t i = 0;
    while (i < q.size()) {
        while (i < q.size() && q[i] == L' ') ++i;
        if (i >= q.size()) break;
        size_t start = i;
        bool quoted = q[i] == L'"';
        if (quoted) { ++i; while (i < q.size() && q[i] != L'"') ++i; if (i < q.size()) ++i; }
        else while (i < q.size() && q[i] != L' ') ++i;
        std::wstring tok = q.substr(start, i - start);
        std::wstring low = Lower(tok);
        bool consumed = true;
        if (!quoted && low.compare(0, 5, L"size:") == 0) { if (!MftParseSizeToken(low.substr(5), f.meta)) consumed = false; }
        else if (!quoted && low.compare(0, 3, L"dm:") == 0) { if (!MftParseDateToken(low.substr(3), f.meta)) consumed = false; }
        else if (!quoted && low.compare(0, 4, L"ext:") == 0) {
            std::wstring list = low.substr(4);
            size_t a = 0;
            while (a < list.size()) {
                size_t b = list.find_first_of(L";,", a);
                if (b == std::wstring::npos) b = list.size();
                std::wstring e = list.substr(a, b - a);
                if (!e.empty() && e[0] == L'.') e.erase(0, 1);
                if (!e.empty()) f.exts.push_back(e);
                a = b + 1;
            }
        }
        else if (!quoted && low.compare(0, 6, L"drive:") == 0) {
            for (wchar_t c : low.substr(6)) if (iswalpha(c)) f.drives.insert((wchar_t)towupper(c));
        }
        else if (!quoted && low.compare(0, 5, L"attr:") == 0) {
            std::wstring v = low.substr(5);
            if (v == L"hidden") { f.attrMask |= FILE_ATTRIBUTE_HIDDEN; f.attrWant |= FILE_ATTRIBUTE_HIDDEN; }
            else if (v == L"system") { f.attrMask |= FILE_ATTRIBUTE_SYSTEM; f.attrWant |= FILE_ATTRIBUTE_SYSTEM; }
            else if (v == L"readonly") { f.attrMask |= FILE_ATTRIBUTE_READONLY; f.attrWant |= FILE_ATTRIBUTE_READONLY; }
            else if (v == L"dir" || v == L"folder") { f.attrMask |= FILE_ATTRIBUTE_DIRECTORY; f.attrWant |= FILE_ATTRIBUTE_DIRECTORY; }
            else if (v == L"file") { f.attrMask |= FILE_ATTRIBUTE_DIRECTORY; }
            else consumed = false;
        }
        else if (!quoted && low.compare(0, 4, L"dup:") == 0) {
            f.dupes = true;
            if (low.substr(4) == L"name") f.dupName = true;
            else if (low.substr(4) == L"date") f.dupDate = true;
        }
        else if (!quoted && low == L"case:1") f.caseSensitive = true;
        else if (!quoted && low == L"word:1") f.wholeWord = true;
        else consumed = false;
        if (!consumed) {
            if (!f.rest.empty()) f.rest.push_back(L' ');
            f.rest += tok;
        }
    }
    return f;
}

// Required terms for the bloom pre-filter: terms reachable through AND only.
static void UltraRequiredTerms(const BoolNode& n, std::vector<std::wstring>& out) {
    if (n.type == BoolNode::TERM) {
        if (!n.term.empty() && n.term.find(L'*') == std::wstring::npos &&
            n.term.find(L'?') == std::wstring::npos) out.push_back(n.term);
        return;
    }
    if (n.type == BoolNode::AND)
        for (const auto& k : n.kids) UltraRequiredTerms(k, out);
}

// 4.75.0 two-phase search: phase 1 collects name candidates under a SHARED
// index lock (no stat/grep/regex-compile inside, regex compiled once);
// phase 2 stats/greps/hashes with no lock held. Totals are honest: the
// display cap and any budget stop set truncated instead of silently cutting.
static UltraResult UltraSearchRun2(const std::wstring& nameQ, const std::wstring& contentQ,
                                   const UltraSearchOpts& optsIn, int cancelGen = 0) {
    ULONGLONG t0 = GetTickCount64();
    UltraResult res;
    auto cancelled = [&]() -> bool {
        return cancelGen != 0 && InterlockedCompareExchange(&g_usLatestGen, 0, 0) != cancelGen;
    };
    UltraSearchOpts opts = optsIn;
    UltraQueryFilters filt = UltraParseFilters(Trim(nameQ));
    if (filt.caseSensitive) opts.caseSensitive = true;
    if (filt.wholeWord) opts.wholeWord = true;
    if (filt.dupes) opts.dupes = true;
    if (!filt.drives.empty() && opts.drives.empty()) opts.drives = filt.drives;
    std::wstring cq = Trim(contentQ);
    bool negateContent = false;   // 4.76.0: files NOT containing the text
    if (cq.size() > 4 && _wcsnicmp(cq.c_str(), L"not:", 4) == 0) {
        negateContent = true;
        cq = Trim(cq.substr(4));
    } else if (cq.size() > 1 && cq[0] == L'!') {
        negateContent = true;
        cq = Trim(cq.substr(1));
    }
    bool wantLarge = (opts.chip == 9);
    bool wantToday = (opts.chip == 10);
    ULONGLONG todayStart = wantToday ? MftLocalDayStart(0, 0) : 0;

    BoolNode boolTree;
    bool haveBool = !opts.useRegex && BoolParseQuery(filt.rest, boolTree);
    if (haveBool && !opts.caseSensitive) BoolLowerTerms(boolTree);
    uint64_t qSig = 0;
    if (haveBool && !opts.caseSensitive) {
        std::vector<std::wstring> req;
        UltraRequiredTerms(boolTree, req);
        for (const auto& t : req) qSig |= MftBloomSig(t.c_str(), t.size());
    }
    std::wregex regex;
    bool regexOk = false;
    if (opts.useRegex && !Trim(filt.rest).empty()) {
        try {
            regex = std::wregex(Trim(filt.rest),
                std::regex_constants::ECMAScript |
                (opts.caseSensitive ? std::regex_constants::syntax_option_type(0)
                                    : std::regex_constants::icase));
            regexOk = true;
        } catch (...) { regexOk = false; }
    }

    const size_t kCandCap = 50000;
    const size_t kRowCap = 2000;
    std::vector<UltraRow> cands;
    size_t nameMatches = 0;

    MftEnsureCs();
    MftLockShared();
    for (const auto& vol : g_mftVols) {
        if (cancelled()) break;
        if (!opts.drives.empty() && vol.letter &&
            opts.drives.find((wchar_t)towupper(vol.letter)) == opts.drives.end()) continue;
        const wchar_t* lpool = vol.lowerPool.c_str();
        const wchar_t* npool = vol.namePool.c_str();
        for (size_t ei = 0; ei < vol.entries.size(); ++ei) {
            if ((ei & 8191) == 0 && cancelled()) break;
            const MftEntry& e = vol.entries[ei];
            if (e.deleted || e.parentIdx == -2) continue;
            if (qSig && (e.sig & qSig) != qSig) continue;
            const wchar_t* nm = lpool + e.lowerOff;
            std::wstring ext;
            if (!e.isDir) {
                for (size_t k = e.nameLen; k > 0; --k)
                    if (nm[k - 1] == L'.') { ext.assign(nm + k, e.nameLen - k); break; }
            }
            if (opts.chip >= 1 && opts.chip <= 8 && !UltraFilterExtGroup(opts.chip, ext, e.isDir != 0)) continue;
            if ((wantLarge || !cq.empty() || opts.dupes) && e.isDir) continue;
            if (!filt.exts.empty() && (e.isDir || !MftExtMatches(nm, e.nameLen, filt.exts))) continue;
            bool nameOk = true;
            if (opts.useRegex) {
                if (regexOk) {
                    std::wstring orig(npool + e.nameOff, e.nameLen);
                    try { nameOk = std::regex_search(orig, regex); }
                    catch (...) { nameOk = false; }
                } else nameOk = Trim(filt.rest).empty();
            } else if (haveBool && !filt.rest.empty()) {
                if (opts.caseSensitive) {
                    std::wstring orig(npool + e.nameOff, e.nameLen);
                    nameOk = BoolEvalNode(boolTree, orig, opts.wholeWord);
                } else {
                    nameOk = BoolEvalNode(boolTree, std::wstring(nm, e.nameLen), opts.wholeWord);
                }
            }
            if (!nameOk) continue;
            ++nameMatches;
            if (cands.size() >= kCandCap) { res.truncated = true; continue; }
            std::wstring fp;
            if (!MftBuildPath(vol, (int32_t)ei, fp)) continue;
            UltraRow row;
            row.fullPath = fp;
            row.name = FileNameOf(fp);
            row.dir = DirOf(fp);
            row.ext = e.isDir ? L"<DIR>" : ext;
            row.isDir = (e.isDir != 0);
            cands.push_back(std::move(row));
        }
    }
    MftUnlockShared();
    if (cancelled()) { res.ms = (DWORD)(GetTickCount64() - t0); return res; }

    // Phase 2 (no lock): stat / filter / content / duplicates.
    bool needStat = wantLarge || wantToday || filt.meta.hasSize || filt.meta.hasDate ||
                    filt.attrMask != 0 || opts.dupes || !cq.empty();
    UltraGrepOpts grepOpts{ opts.caseSensitive, opts.wholeWord };
    std::vector<UltraRow> matched;
    const ULONGLONG kContentBudgetMs = 60000;
    for (auto& row : cands) {
        if (cancelled()) break;
        if (needStat || matched.size() < kRowCap) {
            WIN32_FILE_ATTRIBUTE_DATA fa = {};
            if (GetFileAttributesExW(row.fullPath.c_str(), GetFileExInfoStandard, &fa)) {
                row.size = ((ULONGLONG)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
                row.mtime = ((ULONGLONG)fa.ftLastWriteTime.dwHighDateTime << 32) | fa.ftLastWriteTime.dwLowDateTime;
                row.attrs = fa.dwFileAttributes;
                row.statLoaded = true;
            }
        }
        if (wantLarge && (!row.statLoaded || row.size < 50ULL * 1024 * 1024)) continue;
        if (wantToday && (!row.statLoaded || row.mtime < todayStart)) continue;
        if (filt.meta.hasSize) {
            if (!row.statLoaded) continue;
            ULONGLONG sz = row.size, v = filt.meta.sizeVal;
            bool pass = filt.meta.sizeOp == 0 ? sz > v : (filt.meta.sizeOp == 1 ? sz < v : (sz >= v && sz <= v + v / 20));
            if (!pass) continue;
        }
        if (filt.meta.hasDate && (!row.statLoaded || row.mtime < filt.meta.dmFrom || row.mtime > filt.meta.dmTo)) continue;
        if (filt.attrMask && (!row.statLoaded || (row.attrs & filt.attrMask) != filt.attrWant)) continue;
        if (!cq.empty()) {
            if (GetTickCount64() - t0 > kContentBudgetMs) { res.truncated = true; break; }
            bool contentHit = UltraGrepFileEx(row.fullPath, cq, grepOpts,
                                              row.matchLine, row.snippet, row.matchWhere);
            if (negateContent ? contentHit : !contentHit) continue;
            if (negateContent) { row.matchLine = 0; row.snippet.clear(); row.matchWhere.clear(); }
        }
        matched.push_back(std::move(row));
        if (!opts.dupes && matched.size() >= kRowCap && cq.empty() && !needStat) {
            // keep counting name matches for an honest total
            res.total = nameMatches;
            res.truncated = res.truncated || nameMatches > matched.size();
            res.rows = std::move(matched);
            res.ms = (DWORD)(GetTickCount64() - t0);
            return res;
        }
    }

    if (opts.dupes && !cancelled()) {
        // Group by size (+ optional name/date), then full-content FNV-1a-64.
        std::map<std::wstring, std::vector<size_t>> byKey;
        for (size_t i = 0; i < matched.size(); ++i) {
            const auto& r = matched[i];
            if (r.isDir || !r.statLoaded || r.size == 0) continue;
            std::wstring key = std::to_wstring(r.size);
            if (filt.dupName) key += L"|" + Lower(r.name);
            if (filt.dupDate) key += L"|" + std::to_wstring(r.mtime / 864000000000ULL);
            byKey[key].push_back(i);
        }
        std::map<uint64_t, std::vector<size_t>> byHash;
        size_t hashed = 0;
        for (auto& kv : byKey) {
            if (kv.second.size() < 2) continue;
            for (size_t idx : kv.second) {
                if (cancelled() || hashed >= 5000) { res.truncated = true; break; }
                uint64_t h = 0;
                if (UltraHashFile(matched[idx].fullPath, h)) {
                    byHash[h ^ (matched[idx].size * 1099511628211ULL)].push_back(idx);
                    ++hashed;
                }
            }
        }
        std::vector<UltraRow> dupRows;
        int group = 0;
        for (auto& kv : byHash) {
            if (kv.second.size() < 2) continue;
            ++group;
            for (size_t idx : kv.second) {
                matched[idx].dupGroup = group;
                dupRows.push_back(std::move(matched[idx]));
            }
        }
        matched = std::move(dupRows);
    }

    if (!opts.dupes && !cancelled()) Ultra477MergeExtras(nameQ, negateContent ? L"" : cq, matched);
    res.total = matched.size();
    if (matched.size() > kRowCap) {
        res.truncated = true;
        matched.resize(kRowCap);
    }
    if (nameMatches > cands.size()) res.truncated = true;
    res.rows = std::move(matched);
    res.ms = (DWORD)(GetTickCount64() - t0);
    return res;
}

// Export: 0 CSV, 1 TSV, 2 HTML, 3 JSON, 4 RTF, 5 XLSX, 6 PDF (4.77.0).
static std::wstring UltraExportRows(const std::vector<UltraRow>& rows, int fmt) {
    static const wchar_t* kExts[7] = { L"csv", L"tsv", L"html", L"json", L"rtf", L"xlsx", L"pdf" };
    if (fmt < 0 || fmt > 6) fmt = 0;
    std::wstring dst = HomeDirW() + L"\\Desktop\\UltraSearch-Export-" +
                       std::to_wstring(GetTickCount64() % 100000) + L"." + kExts[fmt];
    if (fmt == 6) return PdfExp477Write(rows, dst) ? dst : std::wstring();
    std::string out;
    auto escCsv = [](const std::wstring& s) {
        std::string u = StToUtf8(s), o = "\"";
        for (char c : u) { if (c == '"') o += "\"\""; else if (c != '\r' && c != '\n') o.push_back(c); }
        return o + "\"";
    };
    auto escHtml = [](const std::wstring& s) {
        std::string u = StToUtf8(s), o;
        for (char c : u) {
            if (c == '&') o += "&amp;";
            else if (c == '<') o += "&lt;";
            else if (c == '>') o += "&gt;";
            else if (c == '"') o += "&quot;";
            else o.push_back(c);
        }
        return o;
    };
    auto escJson = [](const std::wstring& s) {
        std::string u = StToUtf8(s), o = "\"";
        for (BYTE c : u) {
            if (c == '"') o += "\\\"";
            else if (c == '\\') o += "\\\\";
            else if (c == '\n') o += "\\n";
            else if (c == '\r') o += "\\r";
            else if (c == '\t') o += "\\t";
            else if (c < 0x20) { char b[8]; sprintf_s(b, "\\u%04x", c); o += b; }
            else o.push_back((char)c);
        }
        return o + "\"";
    };
    if (fmt == 0 || fmt == 1) {
        char sep = fmt == 0 ? ',' : '\t';
        auto field = [&](const std::wstring& s) {
            if (fmt == 0) return escCsv(s);
            std::string u = StToUtf8(s);
            for (char& c : u) if (c == '\t' || c == '\r' || c == '\n') c = ' ';
            return u;
        };
        out = std::string("Name") + sep + "Folder" + sep + "SizeBytes" + sep + "Modified" + sep +
              "Type" + sep + "MatchLine" + sep + "MatchWhere" + sep + "DupGroup" + sep + "Snippet\n";
        for (const auto& r : rows) {
            out += field(r.name) + sep + field(r.dir) + sep + std::to_string(r.size) + sep +
                   field(UltraFmtFileTime(r.mtime)) + sep + field(r.ext) + sep +
                   std::to_string(r.matchLine) + sep + field(r.matchWhere) + sep +
                   std::to_string(r.dupGroup) + sep + field(r.snippet) + "\n";
        }
    } else if (fmt == 2) {
        out = "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>UltraSearch export</title>"
              "<style>body{font-family:Segoe UI,sans-serif}table{border-collapse:collapse}"
              "td,th{border:1px solid #ccc;padding:4px 8px;text-align:left}</style></head><body>"
              "<h1>UltraSearch export</h1><table><tr><th>Name</th><th>Folder</th><th>Size</th>"
              "<th>Modified</th><th>Type</th><th>Match</th></tr>\n";
        for (const auto& r : rows) {
            out += "<tr><td>" + escHtml(r.name) + "</td><td>" + escHtml(r.dir) + "</td><td>" +
                   std::to_string(r.size) + "</td><td>" + escHtml(UltraFmtFileTime(r.mtime)) +
                   "</td><td>" + escHtml(r.ext) + "</td><td>" + escHtml(r.snippet) + "</td></tr>\n";
        }
        out += "</table></body></html>\n";
    } else if (fmt == 3) {
        out = "[\n";
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& r = rows[i];
            out += "  {\"name\": " + escJson(r.name) + ", \"folder\": " + escJson(r.dir) +
                   ", \"path\": " + escJson(r.fullPath) + ", \"size\": " + std::to_string(r.size) +
                   ", \"modified\": " + escJson(UltraFmtFileTime(r.mtime)) +
                   ", \"type\": " + escJson(r.ext) + ", \"matchLine\": " + std::to_string(r.matchLine) +
                   ", \"matchWhere\": " + escJson(r.matchWhere) +
                   ", \"dupGroup\": " + std::to_string(r.dupGroup) +
                   ", \"snippet\": " + escJson(r.snippet) + "}";
            out += (i + 1 < rows.size() ? ",\n" : "\n");
        }
        out += "]\n";
    } else if (fmt == 4) {
        // RTF with a simple table (\trowd rows).
        out = "{\\rtf1\\ansi\\deff0 {\\fonttbl {\\f0 Segoe UI;}}\\f0\\fs18\n";
        out += "{\\b UltraSearch export}\\par\n";
        auto cell = [&](const std::wstring& v, int widthTwips) {
            return std::string("\\intbl ") + RtfEscape(v) + "\\cell ";
        };
        auto rowLine = [&](const std::wstring& a, const std::wstring& b,
                           const std::wstring& c, const std::wstring& d,
                           const std::wstring& e) {
            out += "\\trowd\\trgaph60\\cellx3400\\cellx8200\\cellx9600\\cellx11400\\cellx12400 ";
            out += cell(a, 3400) + cell(b, 4800) + cell(c, 1400) + cell(d, 1800) + cell(e, 1000);
            out += "\\row\n";
        };
        rowLine(L"Name", L"Folder", L"Size", L"Modified", L"Type");
        for (const auto& r : rows)
            rowLine(r.name, r.dir, std::to_wstring(r.size),
                    UltraFmtFileTime(r.mtime), r.ext);
        out += "}\n";
    } else {
        // XLSX: stored-ZIP of SpreadsheetML parts (inline strings).
        auto escXml = [](const std::wstring& v) {
            std::string u = StToUtf8(v), o;
            for (char c : u) {
                if (c == '&') o += "&amp;";
                else if (c == '<') o += "&lt;";
                else if (c == '>') o += "&gt;";
                else if (c == '"') o += "&quot;";
                else if ((BYTE)c < 0x20 && c != '\t') o.push_back(' ');
                else o.push_back(c);
            }
            return o;
        };
        auto colName = [](int col) {
            std::string n;
            ++col;
            while (col > 0) {
                int rem = (col - 1) % 26;
                n = std::string(1, (char)('A' + rem)) + n;
                col = (col - 1) / 26;
            }
            return n;
        };
        std::string sheet =
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
            "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
            "<sheetData>\n";
        int rowNum = 0;
        auto addRow = [&](const std::vector<std::wstring>& cells,
                          const std::vector<bool>& numeric) {
            ++rowNum;
            sheet += "<row r=\"" + std::to_string(rowNum) + "\">";
            for (size_t c = 0; c < cells.size(); ++c) {
                std::string ref = colName((int)c) + std::to_string(rowNum);
                if (c < numeric.size() && numeric[c]) {
                    sheet += "<c r=\"" + ref + "\"><v>" + StToUtf8(cells[c]) + "</v></c>";
                } else {
                    sheet += "<c r=\"" + ref + "\" t=\"inlineStr\"><is><t xml:space=\"preserve\">" +
                             escXml(cells[c]) + "</t></is></c>";
                }
            }
            sheet += "</row>\n";
        };
        addRow({ L"Name", L"Folder", L"SizeBytes", L"Modified", L"Type",
                 L"MatchLine", L"MatchWhere", L"DupGroup", L"Snippet" },
               { false, false, false, false, false, false, false, false, false });
        for (const auto& r : rows) {
            addRow({ r.name, r.dir, std::to_wstring(r.size),
                     UltraFmtFileTime(r.mtime), r.ext,
                     std::to_wstring(r.matchLine), r.matchWhere,
                     std::to_wstring(r.dupGroup), r.snippet },
                   { false, false, true, false, false, true, false, true, false });
        }
        sheet += "</sheetData></worksheet>\n";
        ZipStoreWriter zw;
        zw.Add("[Content_Types].xml",
               "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
               "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
               "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
               "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
               "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
               "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
               "</Types>");
        zw.Add("_rels/.rels",
               "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
               "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
               "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>"
               "</Relationships>");
        zw.Add("xl/workbook.xml",
               "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
               "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
               "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
               "<sheets><sheet name=\"UltraSearch\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>");
        zw.Add("xl/_rels/workbook.xml.rels",
               "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
               "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
               "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
               "</Relationships>");
        zw.Add("xl/worksheets/sheet1.xml", sheet);
        out = zw.Finish();
    }
    HANDLE f = CreateFileW(dst.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return L"";
    DWORD bw = 0;
    bool ok = WriteFile(f, out.data(), (DWORD)out.size(), &bw, nullptr) && bw == out.size();
    CloseHandle(f);
    return ok ? dst : std::wstring();
}
static std::wstring UltraExportCsv(const std::vector<UltraRow>& rows) {
    return UltraExportRows(rows, 0);
}

static const wchar_t* CLS_ULTRASEARCH = L"StarDesktopUltraSearch";
static HWND g_usWnd = nullptr, g_usNameEdit = nullptr, g_usContEdit = nullptr;
static HFONT g_usFont = nullptr;
static HBRUSH g_usBrush = nullptr;
static std::vector<UltraRow> g_usRows;
static int g_usChip = 0, g_usSel = 0, g_usScroll = 0, g_usSortCol = 0;
static bool g_usSortAsc = true, g_usRegex = false, g_usDrag = false;
static bool g_usCase = false, g_usWord = false, g_usDupes = false;   // 4.75.0 toggles
static POINT g_usDragPt = { 0, 0 };
static std::set<wchar_t> g_usDrives;   // 4.75.0: empty = all drives; Shift-click drive button multi-selects
static int g_usExportFmt = 0;          // 0 CSV 1 TSV 2 HTML 3 JSON (Shift-click Export cycles)
static size_t g_usTotal = 0;
static bool g_usTruncated = false;
static std::wstring g_usLastContentQ;
static std::vector<std::pair<std::wstring, std::wstring>> g_usHistory;
static int g_usHistIdx = -1;
static DWORD g_usLastMs = 0;
static std::set<int> g_usMulti;        // 4.76.0: multi-selected result rows
static int g_usAnchor = 0;             // shift-click / shift-arrow anchor row
static std::wstring g_usBulkStatus;    // 4.76.0: bulk op progress for the footer
static std::vector<std::pair<std::wstring, std::wstring>> g_usLastRename;  // undo info
static std::vector<SavedSearch> g_usSaved;   // 4.76.0: named searches
static bool PromptText(HWND owner, const std::wstring& title, const std::wstring& hint, std::wstring& io);
static std::vector<std::wstring> UltraSelectedPaths() {
    std::vector<std::wstring> out;
    if (g_usMulti.size() > 1) {
        for (int i : g_usMulti)
            if (i >= 0 && i < (int)g_usRows.size()) out.push_back(g_usRows[(size_t)i].fullPath);
    } else if (g_usSel >= 0 && g_usSel < (int)g_usRows.size()) {
        out.push_back(g_usRows[(size_t)g_usSel].fullPath);
    }
    return out;
}
// Ask about collisions up front: returns 0 auto-rename, 1 skip, -1 cancel.
// Never offers silent overwrite.
static int UltraCollisionChoice(HWND h, const std::vector<std::wstring>& paths,
                                const std::wstring& destDir, const std::wstring& pattern) {
    int collisions = 0;
    int idx = 0;
    for (const auto& p : paths) {
        ++idx;
        std::wstring dest;
        if (!pattern.empty())
            dest = DirOf(p) + L"\\" + BulkRenameName(pattern, FileNameOf(p), idx);
        else
            dest = destDir + L"\\" + FileNameOf(p);
        if (_wcsicmp(dest.c_str(), p.c_str()) != 0 &&
            GetFileAttributesW(dest.c_str()) != INVALID_FILE_ATTRIBUTES)
            ++collisions;
    }
    if (collisions == 0) return 0;
    wchar_t msg[512];
    swprintf_s(msg,
        L"%d destination file(s) already exist.\n\n"
        L"Yes = keep both (auto-rename to \"name (2)\")\n"
        L"No = skip those files\n"
        L"Cancel = do nothing\n\nExisting files are never overwritten.",
        collisions);
    int r = MessageBoxW(h, msg, L"UltraSearch bulk operation",
                        MB_YESNOCANCEL | MB_ICONQUESTION | MB_TOPMOST);
    if (r == IDYES) return 0;
    if (r == IDNO) return 1;
    return -1;
}
static void UltraStartBulk(HWND h, int op) {
    if (g_bulkRunning) {
        TipShow(L"Bulk operation running", L"Wait for it to finish or press Esc to cancel.",
                0, false, nullptr, 0, nullptr);
        return;
    }
    std::vector<std::wstring> paths = UltraSelectedPaths();
    if (paths.empty() && op != BULK_UNDO_RENAME) return;
    auto* job = new BulkJob();
    job->wnd = h;
    job->op = op;
    job->paths = paths;
    if (op == BULK_COPY || op == BULK_MOVE) {
        std::wstring dest;
        if (!PickFolderPath(h, dest, op == BULK_COPY ? L"Copy selected files to..."
                                                     : L"Move selected files to...")) {
            delete job;
            return;
        }
        job->destDir = dest;
        int c = UltraCollisionChoice(h, paths, dest, L"");
        if (c < 0) { delete job; return; }
        job->collision = c;
    } else if (op == BULK_RENAME) {
        std::wstring pattern = L"{name} ({n}){ext}";
        wchar_t hint[512];
        swprintf_s(hint,
            L"Pattern for %zu file(s): {name} = stem, {ext} = extension with dot, "
            L"{n} / {n:000} = counter. Example: Report-{n:000}{ext}. "
            L"Collisions auto-rename or skip; undo is offered afterwards.",
            paths.size());
        if (!PromptText(h, L"Bulk rename", hint, pattern) || Trim(pattern).empty()) {
            delete job;
            return;
        }
        job->pattern = pattern;
        int c = UltraCollisionChoice(h, paths, L"", pattern);
        if (c < 0) { delete job; return; }
        job->collision = c;
    } else if (op == BULK_DELETE) {
        wchar_t msg[256];
        swprintf_s(msg, L"Send %zu selected item(s) to the Recycle Bin?", paths.size());
        if (MessageBoxW(h, msg, L"UltraSearch", MB_YESNO | MB_ICONQUESTION | MB_TOPMOST) != IDYES) {
            delete job;
            return;
        }
    } else if (op == BULK_UNDO_RENAME) {
        job->undoPairs = g_usLastRename;
        if (job->undoPairs.empty()) { delete job; return; }
    }
    g_usBulkStatus = L"Starting bulk operation... (Esc cancels)";
    if (!BulkStart(job)) g_usBulkStatus = L"Bulk operation already running";
    InvalidateRect(h, nullptr, FALSE);
}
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
    UltraSearchOpts opts;
};
struct UltraDone {
    int gen;
    UltraResult result;
};
static bool g_usBusy = false;

static DWORD WINAPI UltraWorkerProc(LPVOID p) {
    UltraJob* job = (UltraJob*)p;
    if (!job) return 0;
    if (InterlockedCompareExchange(&g_usLatestGen, 0, 0) == job->gen) {
        auto* done = new UltraDone();
        done->gen = job->gen;
        done->result = UltraSearchRun2(job->nameQ, job->contentQ, job->opts, job->gen);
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
    g_usLastContentQ = cb;
    if (Trim(std::wstring(nb)).size() + Trim(std::wstring(cb)).size() > 0) {
        g_usHistory = UltraHistoryPush(g_usHistory, nb, cb);
        UltraHistorySave(g_usHistory);
        g_usHistIdx = -1;
    }
    UltraSearchOpts opts;
    opts.chip = g_usChip;
    opts.drives = g_usDrives;
    opts.useRegex = g_usRegex;
    opts.caseSensitive = g_usCase;
    opts.wholeWord = g_usWord;
    opts.dupes = g_usDupes;
    auto* job = new UltraJob{ gen, nb, cb, opts };
    HANDLE th = CreateThread(nullptr, 0, UltraWorkerProc, job, 0, nullptr);
    if (th) CloseHandle(th);
    else { delete job; g_usBusy = false; }
    InvalidateRect(g_usWnd, nullptr, FALSE);
}

static WNDPROC g_usEditOrig = nullptr;
static LRESULT CALLBACK UltraEditSubProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN) {
        if (w == VK_ESCAPE) {
            if (g_bulkRunning) { InterlockedExchange(&g_bulkCancel, 1); return 0; }
            DestroyWindow(GetParent(h)); return 0;
        }
        if (w == 'A' && (GetKeyState(VK_CONTROL) & 0x8000) && !g_usRows.empty()) {
            g_usMulti.clear();
            for (int i = 0; i < (int)g_usRows.size(); ++i) g_usMulti.insert(i);
            g_usAnchor = 0;
            InvalidateRect(GetParent(h), nullptr, FALSE);
            return 0;
        }
        if (w == VK_RETURN) {
            if (g_usSel >= 0 && g_usSel < (int)g_usRows.size())
                ShellExecuteW(nullptr, L"open", g_usRows[(size_t)g_usSel].fullPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if ((w == VK_UP || w == VK_DOWN) && (GetKeyState(VK_CONTROL) & 0x8000) && !g_usHistory.empty()) {
            // Ctrl+Up/Down: saved search history (newest first)
            g_usHistIdx += (w == VK_UP) ? 1 : -1;
            if (g_usHistIdx < 0) g_usHistIdx = 0;
            if (g_usHistIdx >= (int)g_usHistory.size()) g_usHistIdx = (int)g_usHistory.size() - 1;
            const auto& e = g_usHistory[(size_t)g_usHistIdx];
            if (g_usNameEdit) SetWindowTextW(g_usNameEdit, e.first.c_str());
            if (g_usContEdit) SetWindowTextW(g_usContEdit, e.second.c_str());
            return 0;
        }
        if ((w == VK_DOWN || w == VK_UP) && !g_usRows.empty()) {
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (!shift) g_usAnchor = g_usSel;
            g_usSel = w == VK_DOWN ? imin((int)g_usRows.size() - 1, g_usSel + 1)
                                   : imax(0, g_usSel - 1);
            if (shift) {
                g_usMulti.clear();
                int lo = imin(g_usAnchor, g_usSel), hi = imax(g_usAnchor, g_usSel);
                for (int i = lo; i <= hi; ++i) g_usMulti.insert(i);
            } else {
                g_usMulti.clear();
                g_usAnchor = g_usSel;
            }
            if (g_usSel >= g_usScroll + 16) g_usScroll = g_usSel - 15;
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
        SendMessageW(g_usNameEdit, 0x1501 /* EM_SETCUEBANNER */, TRUE, (LPARAM)L"Name: boolean AND/OR/NOT, wildcard, size:/dm:/ext:/drive:/attr:/dup: ...");
        SendMessageW(g_usContEdit, 0x1501 /* EM_SETCUEBANNER */, TRUE, (LPARAM)L"Text inside files, ZIP, Office, PDF... (not:<text> = files without it)");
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
                g_usLastMs = d->result.ms;
                g_usTotal = d->result.total;
                g_usTruncated = d->result.truncated;
                g_usRows.swap(d->result.rows);
                if (g_usDupes) {
                    std::stable_sort(g_usRows.begin(), g_usRows.end(),
                        [](const UltraRow& a, const UltraRow& b) {
                            if (a.dupGroup != b.dupGroup) return a.dupGroup < b.dupGroup;
                            return _wcsicmp(a.fullPath.c_str(), b.fullPath.c_str()) < 0;
                        });
                }
                UltraSortRows();
                g_usSel = 0; g_usScroll = 0; g_usMulti.clear(); g_usAnchor = 0;
                InvalidateRect(h, nullptr, FALSE);
            }
            delete d;
        }
        return 0; }
    case WM_APP_ULTRABULK: {
        BulkProgress* p = (BulkProgress*)l;
        if (p) {
            g_usBulkStatus = p->status;
            if (p->done) {
                wchar_t b[512];
                const wchar_t* verb = p->op == BULK_COPY ? L"Copied" :
                                      p->op == BULK_MOVE ? L"Moved" :
                                      p->op == BULK_RENAME ? L"Renamed" :
                                      p->op == BULK_DELETE ? L"Recycled" : L"Rename undone";
                swprintf_s(b, L"%s %d/%d%s%s%s%s%s. Index updates via live tail/USN.",
                           verb, p->doneCount, p->total,
                           p->failed ? L", failed " : L"",
                           p->failed ? std::to_wstring(p->failed).c_str() : L"",
                           p->skipped ? L", skipped " : L"",
                           p->skipped ? std::to_wstring(p->skipped).c_str() : L"",
                           p->cancelled ? L" (cancelled)" : L"");
                g_usBulkStatus = b;
                if ((p->op == BULK_RENAME || p->op == BULK_MOVE) && !p->renamePairs.empty()) {
                    g_usLastRename = p->renamePairs;
                    g_usBulkStatus += L" Undo: right-click Selected > Undo last rename/move.";
                }
                if (p->op == BULK_UNDO_RENAME) g_usLastRename.clear();
                TipShow(L"UltraSearch bulk operation", g_usBulkStatus, 0, false, nullptr, 0, nullptr);
                UltraRunQueryNow();   // refresh rows (index catches up via tail/USN)
            }
            delete p;
            InvalidateRect(h, nullptr, FALSE);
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
                if (!g_usMulti.count(row)) { g_usMulti.clear(); g_usAnchor = row; }
                g_usSel = row; InvalidateRect(h, nullptr, FALSE);
                const std::wstring path = g_usRows[(size_t)row].fullPath;
                HMENU pm = CreatePopupMenu();
                AppendMenuW(pm, MF_STRING, 1, L"Open");
                AppendMenuW(pm, MF_STRING, 2, L"Open containing folder");
                AppendMenuW(pm, MF_STRING, 3, L"Copy full path");
                if (g_usMulti.size() > 1 || !g_usLastRename.empty()) {
                    HMENU sub = CreatePopupMenu();
                    if (g_usMulti.size() > 1) {
                        AppendMenuW(sub, MF_STRING, 101, L"Copy all paths");
                        AppendMenuW(sub, MF_STRING, 102, L"Copy to folder...");
                        AppendMenuW(sub, MF_STRING, 103, L"Move to folder...");
                        AppendMenuW(sub, MF_STRING, 104, L"Rename with pattern...");
                        AppendMenuW(sub, MF_STRING, 105, L"Delete to Recycle Bin");
                        AppendMenuW(sub, MF_SEPARATOR, 0, nullptr);
                        AppendMenuW(sub, MF_STRING, 106, L"Clear selection");
                    }
                    if (!g_usLastRename.empty())
                        AppendMenuW(sub, MF_STRING, 107, L"Undo last rename/move");
                    wchar_t lbl[64];
                    swprintf_s(lbl, L"Selected (%zu)", g_usMulti.size());
                    AppendMenuW(pm, MF_POPUP, (UINT_PTR)sub, lbl);
                }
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
                else if (c == 101) {
                    std::wstring all;
                    for (const auto& pth : UltraSelectedPaths()) { all += pth; all += L"\r\n"; }
                    CopyText(h, all);
                }
                else if (c == 102) UltraStartBulk(h, BULK_COPY);
                else if (c == 103) UltraStartBulk(h, BULK_MOVE);
                else if (c == 104) UltraStartBulk(h, BULK_RENAME);
                else if (c == 105) UltraStartBulk(h, BULK_DELETE);
                else if (c == 106) { g_usMulti.clear(); InvalidateRect(h, nullptr, FALSE); }
                else if (c == 107) UltraStartBulk(h, BULK_UNDO_RENAME);
            }
        }
        (void)mx; return 0; }
    case WM_LBUTTONDOWN: {
        int mx = (short)LOWORD(l), my = (short)HIWORD(l);
        RECT rc; GetClientRect(h, &rc);
        if (my < 34) {
            if (mx >= rc.right - 34) { DestroyWindow(h); return 0; }
            // 4.76.0 Saved searches button
            if (mx >= rc.right - 330 && mx < rc.right - 256) {
                if (g_usSaved.empty()) g_usSaved = SavedLoad();
                HMENU pm = CreatePopupMenu();
                AppendMenuW(pm, MF_STRING, 1, L"Save current search...");
                if (!g_usSaved.empty()) {
                    AppendMenuW(pm, MF_SEPARATOR, 0, nullptr);
                    for (size_t i = 0; i < g_usSaved.size() && i < 40; ++i)
                        AppendMenuW(pm, MF_STRING, (UINT)(100 + i), g_usSaved[i].name.c_str());
                    HMENU del = CreatePopupMenu();
                    for (size_t i = 0; i < g_usSaved.size() && i < 40; ++i)
                        AppendMenuW(del, MF_STRING, (UINT)(200 + i), g_usSaved[i].name.c_str());
                    AppendMenuW(pm, MF_SEPARATOR, 0, nullptr);
                    AppendMenuW(pm, MF_POPUP, (UINT_PTR)del, L"Delete saved search");
                }
                POINT pt; GetCursorPos(&pt);
                int c = TrackPopupMenu(pm, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, h, nullptr);
                DestroyMenu(pm);
                if (c == 1) {
                    std::wstring nm;
                    if (PromptText(h, L"Save search",
                                   L"A name for this search (query, content, filters and toggles are saved).",
                                   nm) && !Trim(nm).empty()) {
                        wchar_t nb[256] = {}, cb[256] = {};
                        if (g_usNameEdit) GetWindowTextW(g_usNameEdit, nb, 256);
                        if (g_usContEdit) GetWindowTextW(g_usContEdit, cb, 256);
                        SavedSearch ss;
                        ss.name = Trim(nm);
                        ss.nameQ = nb;
                        ss.contentQ = cb;
                        ss.chip = g_usChip;
                        for (wchar_t d : g_usDrives) ss.drives.push_back(d);
                        ss.toggles = (g_usRegex ? 1 : 0) | (g_usCase ? 2 : 0) |
                                     (g_usWord ? 4 : 0) | (g_usDupes ? 8 : 0);
                        g_usSaved.erase(std::remove_if(g_usSaved.begin(), g_usSaved.end(),
                            [&](const SavedSearch& e) { return _wcsicmp(e.name.c_str(), ss.name.c_str()) == 0; }),
                            g_usSaved.end());
                        g_usSaved.insert(g_usSaved.begin(), ss);
                        SavedSave(g_usSaved);
                        TipShow(L"Search saved", ss.name, 0, false, nullptr, 0, nullptr);
                    }
                } else if (c >= 100 && c < 140 && c - 100 < (int)g_usSaved.size()) {
                    const SavedSearch& ss = g_usSaved[(size_t)(c - 100)];
                    if (g_usNameEdit) SetWindowTextW(g_usNameEdit, ss.nameQ.c_str());
                    if (g_usContEdit) SetWindowTextW(g_usContEdit, ss.contentQ.c_str());
                    g_usChip = ss.chip;
                    g_usDrives.clear();
                    for (wchar_t d : ss.drives) g_usDrives.insert((wchar_t)towupper(d));
                    g_usRegex = (ss.toggles & 1) != 0;
                    g_usCase = (ss.toggles & 2) != 0;
                    g_usWord = (ss.toggles & 4) != 0;
                    g_usDupes = (ss.toggles & 8) != 0;
                    UltraRunQueryNow();
                } else if (c >= 200 && c < 240 && c - 200 < (int)g_usSaved.size()) {
                    g_usSaved.erase(g_usSaved.begin() + (c - 200));
                    SavedSave(g_usSaved);
                }
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            // 4.75.0 toggles: Aa (case) / Word / Dupes
            if (mx >= rc.right - 250 && mx < rc.right - 190) { g_usCase = !g_usCase; UltraRunQueryNow(); return 0; }
            if (mx >= rc.right - 184 && mx < rc.right - 116) { g_usWord = !g_usWord; UltraRunQueryNow(); return 0; }
            if (mx >= rc.right - 110 && mx < rc.right - 40) { g_usDupes = !g_usDupes; UltraRunQueryNow(); return 0; }
            g_usDrag = true; g_usDragPt = { mx, my }; SetCapture(h);
            return 0;
        }
        // Top-right toolbar toggles: Regex, Drive cycle, Export CSV
        if (my >= 40 && my <= 70 && mx >= 710) {
            if (mx < 782) { g_usRegex = !g_usRegex; UltraRunQueryNow(); }
            else if (mx < 862) {
                // Cycle All -> each present drive -> All; Shift-click toggles
                // that drive in a multi-select set instead.
                std::vector<wchar_t> letters;
                for (const auto& r : MftEnumerateRoots()) if (r.letter) letters.push_back(r.letter);
                bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                if (shift && !letters.empty()) {
                    wchar_t cur = g_usDrives.empty() ? letters[0] : *g_usDrives.rbegin();
                    size_t at = 0;
                    for (size_t i = 0; i < letters.size(); ++i) if (letters[i] == cur) at = i;
                    wchar_t nxt = letters[(at + 1) % letters.size()];
                    if (g_usDrives.count(nxt)) g_usDrives.erase(nxt);
                    else g_usDrives.insert(nxt);
                } else if (g_usDrives.empty()) {
                    if (!letters.empty()) g_usDrives.insert(letters[0]);
                } else if (g_usDrives.size() == 1) {
                    wchar_t cur = *g_usDrives.begin();
                    size_t at = letters.size();
                    for (size_t i = 0; i < letters.size(); ++i) if (letters[i] == cur) at = i;
                    g_usDrives.clear();
                    if (at + 1 < letters.size()) g_usDrives.insert(letters[at + 1]);
                } else {
                    g_usDrives.clear();
                }
                UltraRunQueryNow();
            }
            else {
                if (GetKeyState(VK_SHIFT) & 0x8000) {
                    g_usExportFmt = (g_usExportFmt + 1) % 7;
                    InvalidateRect(h, nullptr, FALSE);
                } else {
                    std::wstring out = UltraExportRows(g_usRows, g_usExportFmt);
                    TipShow(out.empty() ? L"Export failed" : L"UltraSearch exported",
                            out.empty() ? L"Could not write export file." : out,
                            0, false, nullptr, 0, nullptr);
                }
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
        // Table rows (y >= 134): Ctrl-click toggles, Shift-click ranges.
        if (my >= 134 && my < rc.bottom - 30) {
            int row = g_usScroll + (my - 134) / 24;
            if (row >= 0 && row < (int)g_usRows.size()) {
                bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                if (shift) {
                    g_usMulti.clear();
                    int lo = imin(g_usAnchor, row), hi = imax(g_usAnchor, row);
                    for (int i = lo; i <= hi; ++i) g_usMulti.insert(i);
                } else if (ctrl) {
                    if (g_usMulti.empty() && g_usSel != row) g_usMulti.insert(g_usSel);
                    if (g_usMulti.count(row)) g_usMulti.erase(row);
                    else g_usMulti.insert(row);
                    g_usAnchor = row;
                } else {
                    g_usMulti.clear();
                    g_usAnchor = row;
                }
                g_usSel = row;
                InvalidateRect(h, nullptr, FALSE);
            }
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
        static BackBuf s_usBb;   // 4.78.1: reuse, was alloc-per-paint
        HDC mem = s_usBb.Ensure(dc, rc.right, rc.bottom);
        if (!mem) { EndPaint(h, &ps); return 0; }
        {
            Graphics g(mem); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
            FillRectC(g, C_PANEL, 0, 0, rc.right, rc.bottom);
            FillRectC(g, C_ACCENT, 0, 0, rc.right, 3);
            Pen bp(ToColor(C_BORDER), 1.f); g.DrawRectangle(&bp, 0, 0, rc.right - 1, rc.bottom - 1);
            DrawTextC(g, L"UltraSearch & UltraFind  ·  All drives + content (ZIP/Office/PDF)", C_TEXT, RectF(14.f, 8.f, (REAL)rc.right - 300.f, 22.f), 10.5f, true);
            DrawTextC(g, L"\u2715", C_MUTED, RectF((REAL)(rc.right - 32), 6.f, 24.f, 22.f), 10.f, false, StringAlignmentCenter);
            FillRectC(g, C_CONTROL, rc.right - 330, 6, 74, 22);
            DrawTextC(g, L"Saved", C_TEXT, RectF((REAL)(rc.right - 330), 8.f, 74.f, 18.f),
                      8.5f, true, StringAlignmentCenter);
            // 4.75.0 toggles in the title row: Aa / Word / Dupes
            {
                struct Tog { const wchar_t* label; bool on; int x0, x1; };
                Tog togs[3] = { { L"Aa", g_usCase, rc.right - 250, rc.right - 190 },
                                { L"Word", g_usWord, rc.right - 184, rc.right - 116 },
                                { L"Dupes", g_usDupes, rc.right - 110, rc.right - 40 } };
                for (const auto& t : togs) {
                    FillRectC(g, t.on ? C_ACCENT : C_CONTROL, t.x0, 6, t.x1 - t.x0, 22);
                    DrawTextC(g, t.label, t.on ? RGB(16, 20, 28) : C_TEXT,
                              RectF((REAL)t.x0, 8.f, (REAL)(t.x1 - t.x0), 18.f), 8.5f, true, StringAlignmentCenter);
                }
            }
            // Toolbar buttons right of edit boxes
            FillRectC(g, g_usRegex ? C_ACCENT : C_CONTROL, 710, 42, 68, 26);
            DrawTextC(g, L"Regex", g_usRegex ? RGB(16, 20, 28) : C_TEXT, RectF(710.f, 42.f, 68.f, 26.f), 8.5f, true, StringAlignmentCenter);
            std::wstring dlbl = L"All Drives";
            if (!g_usDrives.empty()) {
                dlbl.clear();
                for (wchar_t c : g_usDrives) { if (!dlbl.empty()) dlbl += L" "; dlbl.push_back(c); dlbl += L":"; }
            }
            FillRectC(g, C_CONTROL, 784, 42, 74, 26);
            DrawTextC(g, dlbl, C_TEXT, RectF(784.f, 42.f, 74.f, 26.f), 8.5f, true, StringAlignmentCenter);
            FillRectC(g, C_CONTROL, 864, 42, 82, 26);
            {
                static const wchar_t* kFmt[7] = { L"Export CSV", L"Export TSV", L"Export HTML", L"Export JSON", L"Export RTF", L"Export XLSX", L"Export PDF" };
                DrawTextC(g, kFmt[g_usExportFmt], C_TEXT, RectF(864.f, 42.f, 82.f, 26.f), 8.5f, true, StringAlignmentCenter);
            }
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
                if (idx == g_usSel || g_usMulti.count(idx))
                    FillRectC(g, idx == g_usSel ? C_HOVER : C_CONTROL, 10, ry, tableW - 10, 23);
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
                if (r.dupGroup) pv += L"\nDuplicate group #" + std::to_wstring(r.dupGroup);
                if (!r.matchWhere.empty()) pv += L"\nMatch inside: " + r.matchWhere;
                DrawTextC(g, pv, C_TEXT, RectF((REAL)(px + 8), 162.f, (REAL)(pw - 16), 110.f), 8.f, false, StringAlignmentNear, true);
                if (!r.snippet.empty()) {
                    std::wstring head = L"Match (Line " + std::to_wstring(r.matchLine) + L"):";
                    DrawTextC(g, head, C_ACCENT, RectF((REAL)(px + 8), 276.f, (REAL)(pw - 16), 18.f), 8.f, true);
                    // Highlighted snippet: accent wash behind the matched text.
                    std::wstring snip = r.snippet;
                    std::wstring needle = Trim(g_usLastContentQ);
                    size_t hit = needle.empty() ? std::wstring::npos
                                                : Lower(snip).find(Lower(needle));
                    Font snipFont(L"Segoe UI", 8.f, FontStyleRegular, UnitPoint);
                    RectF layout((REAL)(px + 8), 296.f, (REAL)(pw - 16), (REAL)imax(20, ph - 170));
                    if (hit != std::wstring::npos) {
                        RectF before;
                        g.MeasureString(snip.substr(0, hit).c_str(), -1, &snipFont, layout, &before);
                        RectF matchBox;
                        std::wstring prefix = snip.substr(0, hit) + needle;
                        g.MeasureString(prefix.c_str(), -1, &snipFont, layout, &matchBox);
                        REAL hx = layout.X + before.Width;
                        REAL hw = matchBox.Width - before.Width;
                        if (hw > 2.f && hx + hw <= layout.X + layout.Width)
                            FillRectC(g, C_ACCENT, (int)hx, (int)layout.Y, (int)hw, 16);
                    }
                    DrawTextC(g, snip, C_TEXT, layout, 8.f, false, StringAlignmentNear, true);
                }
            }
            // Footer status bar
            wchar_t sb[640];
            if (!g_usBulkStatus.empty() && (g_bulkRunning || g_usBusy)) {
                swprintf_s(sb, L"%s   |   Esc cancels", g_usBulkStatus.c_str());
            } else if (g_usBusy) {
                swprintf_s(sb, L"Searching all-drives index (%zu items)...   |   Esc closes", g_mftTotalCount);
            } else if (g_usTruncated || g_usTotal > g_usRows.size()) {
                swprintf_s(sb, L"Showing %zu of %s%zu results in %lu ms  ·  index: %zu items   |   AND/OR/NOT, size:, dm:, ext:, drive:, attr:, dup: filters · Ctrl+Up history",
                           g_usRows.size(), g_usTruncated ? L"at least " : L"", g_usTotal,
                           (unsigned long)g_usLastMs, g_mftTotalCount);
            } else {
                swprintf_s(sb, L"%zu results in %lu ms  ·  index: %zu items   |   AND/OR/NOT, size:, dm:, ext:, drive:, attr:, dup: filters · Ctrl+Up history · Esc closes",
                           g_usRows.size(), (unsigned long)g_usLastMs, g_mftTotalCount);
            }
            {
                std::wstring foot = sb;
                if (g_usMulti.size() > 1)
                    foot += L"   |   " + std::to_wstring(g_usMulti.size()) +
                            L" selected (right-click > Selected)";
                else if (!g_usBulkStatus.empty() && !g_bulkRunning)
                    foot = g_usBulkStatus;
                DrawTextC(g, foot, C_MUTED, RectF(14.f, (REAL)(rc.bottom - 24), (REAL)rc.right - 28.f, 18.f), 8.f);
            }
        }
        FlickerNotePaint(h);
        BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left,
               ps.rcPaint.bottom - ps.rcPaint.top, mem, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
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
    if (g_usHistory.empty()) g_usHistory = UltraHistoryLoad();
    if (g_usSaved.empty()) g_usSaved = SavedLoad();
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
