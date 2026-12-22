#pragma once
// ----------------------------------------------------------------------------
// xp-compat.h: Windows XP SP3 (32-bit, subsystem 5.01) compatibility shims.
// Included by main.cpp ONLY when compiling with -DSTAR_XP.
// Replaces hard Vista+/Win7+/Win10+ imports (dwmapi.dll, SRWLOCK, GetTickCount64,
// GetTime/DateFormatEx, DynamicTZ, CancelIoEx, QueryFullProcessImageNameW,
// OpenFileById, GetFinalPathNameByHandleW, SetProcessMitigationPolicy,
// SetThreadStackGuarantee, RegDeleteTreeW/RegCopyTreeW, SHGetKnownFolderPath,
// SHCreateItemFromParsingName, SHGetStockIconInfo, Add/RemoveClipboardFormatListener,
// SetProcessDPIAware, inet_pton/ntop, and msvcrt.dll *_s functions) with
// dynamic GetProcAddress resolvers + XP-native fallbacks so StarDesktopXP.exe
// runs cleanly on Windows XP SP3 AND transparently uses newer APIs on Vista+.
// ----------------------------------------------------------------------------
#ifdef STAR_XP

#include <cstdarg>
#include <cstdio>
#include <cwchar>

static inline HMODULE XpMod(HMODULE& slot, const wchar_t* dll) {
    if (!slot) slot = LoadLibraryW(dll);
    return slot;
}
template <typename Fn>
static inline Fn XpProc(HMODULE mod, const char* name) {
    return mod ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(mod, name))) : nullptr;
}

// ---- 1. dwmapi.dll (Vista+ only) -------------------------------------------
static HMODULE g_xpDwmMod = nullptr;

static HRESULT WINAPI XpDwmFlush() {
    using Fn = HRESULT (WINAPI*)();
    Fn f = XpProc<Fn>(XpMod(g_xpDwmMod, L"dwmapi.dll"), "DwmFlush");
    return f ? f() : E_NOTIMPL;
}
static HRESULT WINAPI XpDwmGetColorizationColor(DWORD* pcr, BOOL* pfOpaque) {
    using Fn = HRESULT (WINAPI*)(DWORD*, BOOL*);
    Fn f = XpProc<Fn>(XpMod(g_xpDwmMod, L"dwmapi.dll"), "DwmGetColorizationColor");
    if (f) return f(pcr, pfOpaque);
    if (pcr) *pcr = 0;
    if (pfOpaque) *pfOpaque = TRUE;
    return E_NOTIMPL;
}
static HRESULT WINAPI XpDwmGetWindowAttribute(HWND h, DWORD attr, PVOID pv, DWORD cb) {
    using Fn = HRESULT (WINAPI*)(HWND, DWORD, PVOID, DWORD);
    Fn f = XpProc<Fn>(XpMod(g_xpDwmMod, L"dwmapi.dll"), "DwmGetWindowAttribute");
    return f ? f(h, attr, pv, cb) : E_NOTIMPL;
}
static HRESULT WINAPI XpDwmSetWindowAttribute(HWND h, DWORD attr, LPCVOID pv, DWORD cb) {
    using Fn = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    Fn f = XpProc<Fn>(XpMod(g_xpDwmMod, L"dwmapi.dll"), "DwmSetWindowAttribute");
    return f ? f(h, attr, pv, cb) : E_NOTIMPL;
}
static HRESULT WINAPI XpDwmIsCompositionEnabled(BOOL* pf) {
    using Fn = HRESULT (WINAPI*)(BOOL*);
    Fn f = XpProc<Fn>(XpMod(g_xpDwmMod, L"dwmapi.dll"), "DwmIsCompositionEnabled");
    if (f) return f(pf);
    if (pf) *pf = FALSE;
    return S_OK;
}
static HRESULT WINAPI XpDwmRegisterThumbnail(HWND dst, HWND src, PHTHUMBNAIL ph) {
    using Fn = HRESULT (WINAPI*)(HWND, HWND, PHTHUMBNAIL);
    Fn f = XpProc<Fn>(XpMod(g_xpDwmMod, L"dwmapi.dll"), "DwmRegisterThumbnail");
    if (f) return f(dst, src, ph);
    if (ph) *ph = nullptr;
    return E_NOTIMPL;
}
static HRESULT WINAPI XpDwmUnregisterThumbnail(HTHUMBNAIL h) {
    using Fn = HRESULT (WINAPI*)(HTHUMBNAIL);
    Fn f = XpProc<Fn>(XpMod(g_xpDwmMod, L"dwmapi.dll"), "DwmUnregisterThumbnail");
    return f ? f(h) : E_NOTIMPL;
}
static HRESULT WINAPI XpDwmUpdateThumbnailProperties(HTHUMBNAIL h, const DWM_THUMBNAIL_PROPERTIES* p) {
    using Fn = HRESULT (WINAPI*)(HTHUMBNAIL, const DWM_THUMBNAIL_PROPERTIES*);
    Fn f = XpProc<Fn>(XpMod(g_xpDwmMod, L"dwmapi.dll"), "DwmUpdateThumbnailProperties");
    return f ? f(h, p) : E_NOTIMPL;
}
static HRESULT WINAPI XpDwmQueryThumbnailSourceSize(HTHUMBNAIL h, PSIZE ps) {
    using Fn = HRESULT (WINAPI*)(HTHUMBNAIL, PSIZE);
    Fn f = XpProc<Fn>(XpMod(g_xpDwmMod, L"dwmapi.dll"), "DwmQueryThumbnailSourceSize");
    return f ? f(h, ps) : E_NOTIMPL;
}
#define DwmFlush                     XpDwmFlush
#define DwmGetColorizationColor      XpDwmGetColorizationColor
#define DwmGetWindowAttribute        XpDwmGetWindowAttribute
#define DwmSetWindowAttribute        XpDwmSetWindowAttribute
#define DwmIsCompositionEnabled      XpDwmIsCompositionEnabled
#define DwmRegisterThumbnail         XpDwmRegisterThumbnail
#define DwmUnregisterThumbnail       XpDwmUnregisterThumbnail
#define DwmUpdateThumbnailProperties XpDwmUpdateThumbnailProperties
#define DwmQueryThumbnailSourceSize  XpDwmQueryThumbnailSourceSize

// ---- 2. KERNEL32.dll Vista+ shims ------------------------------------------
// SRWLOCK: atomic spinlock stored directly in SRWLOCK::Ptr (works with SRWLOCK_INIT = {0}, XP-native!)
static inline void XpAcquireSRWLockExclusive(PSRWLOCK lk) {
    volatile LONG* slot = reinterpret_cast<volatile LONG*>(&lk->Ptr);
    while (InterlockedCompareExchange(slot, 1, 0) != 0) SwitchToThread();
}
static inline void XpReleaseSRWLockExclusive(PSRWLOCK lk) {
    volatile LONG* slot = reinterpret_cast<volatile LONG*>(&lk->Ptr);
    InterlockedExchange(slot, 0);
}
static inline BOOLEAN XpTryAcquireSRWLockExclusive(PSRWLOCK lk) {
    volatile LONG* slot = reinterpret_cast<volatile LONG*>(&lk->Ptr);
    return InterlockedCompareExchange(slot, 1, 0) == 0 ? TRUE : FALSE;
}
static inline void XpAcquireSRWLockShared(PSRWLOCK lk) { XpAcquireSRWLockExclusive(lk); }
static inline void XpReleaseSRWLockShared(PSRWLOCK lk) { XpReleaseSRWLockExclusive(lk); }
static inline BOOLEAN XpTryAcquireSRWLockShared(PSRWLOCK lk) { return XpTryAcquireSRWLockExclusive(lk); }

#define AcquireSRWLockExclusive    XpAcquireSRWLockExclusive
#define ReleaseSRWLockExclusive    XpReleaseSRWLockExclusive
#define TryAcquireSRWLockExclusive XpTryAcquireSRWLockExclusive
#define AcquireSRWLockShared       XpAcquireSRWLockShared
#define ReleaseSRWLockShared       XpReleaseSRWLockShared
#define TryAcquireSRWLockShared    XpTryAcquireSRWLockShared

static VOID WINAPI XpInitializeConditionVariable(PCONDITION_VARIABLE cv) {
    using Fn = VOID (WINAPI*)(PCONDITION_VARIABLE);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"kernel32.dll"), "InitializeConditionVariable");
    if (fn) { fn(cv); return; }
    if (cv) cv->Ptr = nullptr;
}
static VOID WINAPI XpWakeConditionVariable(PCONDITION_VARIABLE cv) {
    using Fn = VOID (WINAPI*)(PCONDITION_VARIABLE);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"kernel32.dll"), "WakeConditionVariable");
    if (fn) { fn(cv); return; }
    if (cv) InterlockedIncrement((volatile LONG*)&cv->Ptr);
}
static VOID WINAPI XpWakeAllConditionVariable(PCONDITION_VARIABLE cv) {
    using Fn = VOID (WINAPI*)(PCONDITION_VARIABLE);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"kernel32.dll"), "WakeAllConditionVariable");
    if (fn) { fn(cv); return; }
    if (cv) InterlockedIncrement((volatile LONG*)&cv->Ptr);
}
static BOOL WINAPI XpSleepConditionVariableCS(PCONDITION_VARIABLE cv, PCRITICAL_SECTION cs, DWORD ms) {
    using Fn = BOOL (WINAPI*)(PCONDITION_VARIABLE, PCRITICAL_SECTION, DWORD);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"kernel32.dll"), "SleepConditionVariableCS");
    if (fn) return fn(cv, cs, ms);
    if (!cv || !cs) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    LONG gen = InterlockedCompareExchange((volatile LONG*)&cv->Ptr, 0, 0);
    DWORD t0 = GetTickCount();
    LeaveCriticalSection(cs);
    BOOL woke = FALSE;
    for (;;) {
        if (InterlockedCompareExchange((volatile LONG*)&cv->Ptr, 0, 0) != gen) { woke = TRUE; break; }
        if (ms != INFINITE && (GetTickCount() - t0) >= ms) break;
        Sleep(1);
    }
    EnterCriticalSection(cs);
    if (!woke) SetLastError(ERROR_TIMEOUT);
    return woke;
}
#define InitializeConditionVariable XpInitializeConditionVariable
#define WakeConditionVariable       XpWakeConditionVariable
#define WakeAllConditionVariable    XpWakeAllConditionVariable
#define SleepConditionVariableCS    XpSleepConditionVariableCS

static ULONGLONG WINAPI XpGetTickCount64() {
    using Fn = ULONGLONG (WINAPI*)();
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"kernel32.dll"), "GetTickCount64");
    if (fn) return fn();
    static volatile LONG s_lock = 0;
    static DWORD s_last = 0;
    static ULONGLONG s_high = 0;
    while (InterlockedCompareExchange(&s_lock, 1, 0) != 0) SwitchToThread();
    DWORD cur = GetTickCount();
    if (cur < s_last) s_high += 0x100000000ULL;
    s_last = cur;
    ULONGLONG res = s_high | (ULONGLONG)cur;
    InterlockedExchange(&s_lock, 0);
    return res;
}
#define GetTickCount64 XpGetTickCount64

static int WINAPI XpGetTimeFormatEx(LPCWSTR, DWORD flags, const SYSTEMTIME* st, LPCWSTR fmt, LPWSTR buf, int cch) {
    return GetTimeFormatW(LOCALE_USER_DEFAULT, flags, st, fmt, buf, cch);
}
static int WINAPI XpGetDateFormatEx(LPCWSTR, DWORD flags, const SYSTEMTIME* st, LPCWSTR fmt, LPWSTR buf, int cch, LPCWSTR) {
    return GetDateFormatW(LOCALE_USER_DEFAULT, flags, st, fmt, buf, cch);
}
#define GetTimeFormatEx XpGetTimeFormatEx
#define GetDateFormatEx XpGetDateFormatEx

static DWORD WINAPI XpGetDynamicTimeZoneInformation(PDYNAMIC_TIME_ZONE_INFORMATION p) {
    using Fn = DWORD (WINAPI*)(PDYNAMIC_TIME_ZONE_INFORMATION);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"kernel32.dll"), "GetDynamicTimeZoneInformation");
    if (fn) return fn(p);
    TIME_ZONE_INFORMATION tz = {};
    DWORD r = GetTimeZoneInformation(&tz);
    if (r == TIME_ZONE_ID_INVALID || !p) return r;
    memset(p, 0, sizeof(*p));
    p->Bias = tz.Bias;
    memcpy(p->StandardName, tz.StandardName, sizeof(tz.StandardName));
    p->StandardDate = tz.StandardDate; p->StandardBias = tz.StandardBias;
    memcpy(p->DaylightName, tz.DaylightName, sizeof(tz.DaylightName));
    p->DaylightDate = tz.DaylightDate; p->DaylightBias = tz.DaylightBias;
    memcpy(p->TimeZoneKeyName, tz.StandardName, sizeof(tz.StandardName));
    return r;
}
static BOOL WINAPI XpSetDynamicTimeZoneInformation(const DYNAMIC_TIME_ZONE_INFORMATION* p) {
    using Fn = BOOL (WINAPI*)(const DYNAMIC_TIME_ZONE_INFORMATION*);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"kernel32.dll"), "SetDynamicTimeZoneInformation");
    if (fn) return fn(p);
    if (!p) return FALSE;
    TIME_ZONE_INFORMATION tz = {};
    tz.Bias = p->Bias;
    memcpy(tz.StandardName, p->StandardName, sizeof(tz.StandardName));
    tz.StandardDate = p->StandardDate; tz.StandardBias = p->StandardBias;
    memcpy(tz.DaylightName, p->DaylightName, sizeof(tz.DaylightName));
    tz.DaylightDate = p->DaylightDate; tz.DaylightBias = p->DaylightBias;
    return SetTimeZoneInformation(&tz);
}
#define GetDynamicTimeZoneInformation XpGetDynamicTimeZoneInformation
#define SetDynamicTimeZoneInformation XpSetDynamicTimeZoneInformation

static BOOL WINAPI XpCancelIoEx(HANDLE hFile, LPOVERLAPPED lpOv) {
    using Fn = BOOL (WINAPI*)(HANDLE, LPOVERLAPPED);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"kernel32.dll"), "CancelIoEx");
    if (fn) return fn(hFile, lpOv);
    return CancelIo(hFile);
}
#define CancelIoEx XpCancelIoEx

static BOOL WINAPI XpQueryFullProcessImageNameW(HANDLE hProc, DWORD flags, LPWSTR buf, PDWORD size) {
    using Fn = BOOL (WINAPI*)(HANDLE, DWORD, LPWSTR, PDWORD);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"kernel32.dll"), "QueryFullProcessImageNameW");
    if (fn) return fn(hProc, flags, buf, size);
    if (!buf || !size || *size == 0) return FALSE;
    static HMODULE psapi = nullptr;
    using FnPs = DWORD (WINAPI*)(HANDLE, HMODULE, LPWSTR, DWORD);
    FnPs fps = XpProc<FnPs>(XpMod(psapi, L"psapi.dll"), "GetModuleFileNameExW");
    if (!fps) return FALSE;
    DWORD n = fps(hProc, nullptr, buf, *size);
    if (n == 0 || n >= *size) return FALSE;
    *size = n;
    return TRUE;
}
#define QueryFullProcessImageNameW XpQueryFullProcessImageNameW

static DWORD WINAPI XpGetFinalPathNameByHandleW(HANDLE hFile, LPWSTR buf, DWORD cch, DWORD flags) {
    using Fn = DWORD (WINAPI*)(HANDLE, LPWSTR, DWORD, DWORD);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"kernel32.dll"), "GetFinalPathNameByHandleW");
    return fn ? fn(hFile, buf, cch, flags) : 0;
}
#define GetFinalPathNameByHandleW XpGetFinalPathNameByHandleW

static HANDLE WINAPI XpOpenFileById(HANDLE hVol, LPFILE_ID_DESCRIPTOR id, DWORD acc, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD flags) {
    using Fn = HANDLE (WINAPI*)(HANDLE, LPFILE_ID_DESCRIPTOR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"kernel32.dll"), "OpenFileById");
    return fn ? fn(hVol, id, acc, share, sa, flags) : INVALID_HANDLE_VALUE;
}
#define OpenFileById XpOpenFileById

static BOOL WINAPI XpSetProcessMitigationPolicy(PROCESS_MITIGATION_POLICY pol, PVOID buf, SIZE_T len) {
    using Fn = BOOL (WINAPI*)(PROCESS_MITIGATION_POLICY, PVOID, SIZE_T);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"kernel32.dll"), "SetProcessMitigationPolicy");
    return fn ? fn(pol, buf, len) : FALSE;
}
#define SetProcessMitigationPolicy XpSetProcessMitigationPolicy

static BOOL WINAPI XpSetThreadStackGuarantee(PULONG stackSizeInBytes) {
    using Fn = BOOL (WINAPI*)(PULONG);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"kernel32.dll"), "SetThreadStackGuarantee");
    return fn ? fn(stackSizeInBytes) : FALSE;
}
#define SetThreadStackGuarantee XpSetThreadStackGuarantee

// ---- 3. ADVAPI32.dll Vista+ shims ------------------------------------------
static LSTATUS WINAPI XpRegDeleteTreeW(HKEY hKey, LPCWSTR subKey) {
    using Fn = LSTATUS (WINAPI*)(HKEY, LPCWSTR);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"advapi32.dll"), "RegDeleteTreeW");
    if (fn) return fn(hKey, subKey);
    HKEY target = hKey;
    if (subKey && *subKey) {
        LSTATUS r = RegOpenKeyExW(hKey, subKey, 0, KEY_READ | KEY_WRITE | DELETE, &target);
        if (r != ERROR_SUCCESS) return r;
    }
    wchar_t name[256];
    for (;;) {
        DWORD sz = 256;
        LSTATUS e = RegEnumKeyExW(target, 0, name, &sz, nullptr, nullptr, nullptr, nullptr);
        if (e != ERROR_SUCCESS) break;
        XpRegDeleteTreeW(target, name);
        RegDeleteKeyW(target, name);
    }
    if (subKey && *subKey) {
        RegCloseKey(target);
        return RegDeleteKeyW(hKey, subKey);
    }
    return ERROR_SUCCESS;
}
static LSTATUS WINAPI XpRegCopyTreeW(HKEY hSrc, LPCWSTR subKey, HKEY hDst) {
    using Fn = LSTATUS (WINAPI*)(HKEY, LPCWSTR, HKEY);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"advapi32.dll"), "RegCopyTreeW");
    return fn ? fn(hSrc, subKey, hDst) : ERROR_CALL_NOT_IMPLEMENTED;
}
#define RegDeleteTreeW XpRegDeleteTreeW
#define RegCopyTreeW   XpRegCopyTreeW

// ---- 4. SHELL32.dll Vista+ shims -------------------------------------------
static HRESULT WINAPI XpSHGetKnownFolderPath(REFKNOWNFOLDERID rfid, DWORD flags, HANDLE tok, PWSTR* ppszPath) {
    using Fn = HRESULT (WINAPI*)(REFKNOWNFOLDERID, DWORD, HANDLE, PWSTR*);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"shell32.dll"), "SHGetKnownFolderPath");
    if (fn) return fn(rfid, flags, tok, ppszPath);
    if (!ppszPath) return E_POINTER;
    *ppszPath = nullptr;
    int csidl = CSIDL_PROFILE;
    if (IsEqualGUID(rfid, FOLDERID_Desktop)) csidl = CSIDL_DESKTOPDIRECTORY;
    else if (IsEqualGUID(rfid, FOLDERID_LocalAppData)) csidl = CSIDL_LOCAL_APPDATA;
    else if (IsEqualGUID(rfid, FOLDERID_Documents)) csidl = CSIDL_PERSONAL;
    else if (IsEqualGUID(rfid, FOLDERID_Pictures)) csidl = CSIDL_MYPICTURES;
    else if (IsEqualGUID(rfid, FOLDERID_Music)) csidl = CSIDL_MYMUSIC;
    else if (IsEqualGUID(rfid, FOLDERID_Videos)) csidl = CSIDL_MYVIDEO;
    else if (IsEqualGUID(rfid, FOLDERID_Downloads)) csidl = CSIDL_PERSONAL;
    wchar_t buf[MAX_PATH] = {};
    HRESULT hr = SHGetFolderPathW(nullptr, csidl, tok, SHGFP_TYPE_CURRENT, buf);
    if (FAILED(hr)) return hr;
    size_t n = wcslen(buf) + 1;
    PWSTR out = (PWSTR)CoTaskMemAlloc(n * sizeof(wchar_t));
    if (!out) return E_OUTOFMEMORY;
    memcpy(out, buf, n * sizeof(wchar_t));
    *ppszPath = out;
    return S_OK;
}
static HRESULT WINAPI XpSHCreateItemFromParsingName(PCWSTR path, IBindCtx* pbc, REFIID riid, void** ppv) {
    using Fn = HRESULT (WINAPI*)(PCWSTR, IBindCtx*, REFIID, void**);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"shell32.dll"), "SHCreateItemFromParsingName");
    if (fn) return fn(path, pbc, riid, ppv);
    if (ppv) *ppv = nullptr;
    return E_NOTIMPL;
}
static HRESULT WINAPI XpSHGetStockIconInfo(SHSTOCKICONID siid, UINT uFlags, SHSTOCKICONINFO* psii) {
    using Fn = HRESULT (WINAPI*)(SHSTOCKICONID, UINT, SHSTOCKICONINFO*);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"shell32.dll"), "SHGetStockIconInfo");
    return fn ? fn(siid, uFlags, psii) : E_NOTIMPL;
}
static ULONG WINAPI XpSHChangeNotifyRegister(HWND hwnd, int fSources, LONG fEvents, UINT wMsg, int cEntries, const SHChangeNotifyEntry* pshcne) {
    using Fn = ULONG (WINAPI*)(HWND, int, LONG, UINT, int, const SHChangeNotifyEntry*);
    static Fn fn = []() -> Fn {
        HMODULE m = GetModuleHandleW(L"shell32.dll");
        if (!m) m = LoadLibraryW(L"shell32.dll");
        if (!m) return nullptr;
        Fn p = XpProc<Fn>(m, "SHChangeNotifyRegister");
        if (!p) p = XpProc<Fn>(m, MAKEINTRESOURCEA(2));
        return p;
    }();
    return fn ? fn(hwnd, fSources, fEvents, wMsg, cEntries, pshcne) : 0;
}
static BOOL WINAPI XpSHChangeNotifyDeregister(ULONG ulID) {
    using Fn = BOOL (WINAPI*)(ULONG);
    static Fn fn = []() -> Fn {
        HMODULE m = GetModuleHandleW(L"shell32.dll");
        if (!m) m = LoadLibraryW(L"shell32.dll");
        if (!m) return nullptr;
        Fn p = XpProc<Fn>(m, "SHChangeNotifyDeregister");
        if (!p) p = XpProc<Fn>(m, MAKEINTRESOURCEA(4));
        return p;
    }();
    return fn ? fn(ulID) : FALSE;
}
#define SHGetKnownFolderPath        XpSHGetKnownFolderPath
#define SHCreateItemFromParsingName XpSHCreateItemFromParsingName
#define SHGetStockIconInfo          XpSHGetStockIconInfo
#define SHChangeNotifyRegister      XpSHChangeNotifyRegister
#define SHChangeNotifyDeregister    XpSHChangeNotifyDeregister

// ---- 5. USER32.dll Vista+ shims --------------------------------------------
static BOOL WINAPI XpAddClipboardFormatListener(HWND h) {
    using Fn = BOOL (WINAPI*)(HWND);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"user32.dll"), "AddClipboardFormatListener");
    return fn ? fn(h) : FALSE;
}
static BOOL WINAPI XpRemoveClipboardFormatListener(HWND h) {
    using Fn = BOOL (WINAPI*)(HWND);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"user32.dll"), "RemoveClipboardFormatListener");
    return fn ? fn(h) : FALSE;
}
static BOOL WINAPI XpSetProcessDPIAware() {
    using Fn = BOOL (WINAPI*)();
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"user32.dll"), "SetProcessDPIAware");
    return fn ? fn() : FALSE;
}
#define AddClipboardFormatListener    XpAddClipboardFormatListener
#define RemoveClipboardFormatListener XpRemoveClipboardFormatListener
#define SetProcessDPIAware            XpSetProcessDPIAware

// ---- 6. WS2_32.dll Vista+ shims (inet_pton / inet_ntop / InetPtonW / InetNtopW)
static int WINAPI XpInetPtonA(int af, const char* src, void* dst) {
    if (!src || !dst) return -1;
    if (af == AF_INET) {
        unsigned a = 0, b = 0, c = 0, d = 0; char extra = 0;
        if (sscanf(src, "%u.%u.%u.%u%c", &a, &b, &c, &d, &extra) == 4 &&
            a <= 255 && b <= 255 && c <= 255 && d <= 255) {
            unsigned char* p = (unsigned char*)dst;
            p[0] = (unsigned char)a; p[1] = (unsigned char)b; p[2] = (unsigned char)c; p[3] = (unsigned char)d;
            return 1;
        }
        return 0;
    }
    using Fn = int (WINAPI*)(int, const char*, void*);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"ws2_32.dll"), "inet_pton");
    return fn ? fn(af, src, dst) : 0;
}
static const char* WINAPI XpInetNtopA(int af, const void* src, char* dst, size_t cnt) {
    if (!src || !dst || cnt == 0) return nullptr;
    if (af == AF_INET) {
        const unsigned char* p = (const unsigned char*)src;
        int n = _snprintf(dst, cnt, "%u.%u.%u.%u", p[0], p[1], p[2], p[3]);
        if (n < 0 || (size_t)n >= cnt) { dst[cnt - 1] = 0; return nullptr; }
        return dst;
    }
    using Fn = const char* (WINAPI*)(int, const void*, char*, size_t);
    static Fn fn = XpProc<Fn>(GetModuleHandleW(L"ws2_32.dll"), "inet_ntop");
    return fn ? fn(af, src, dst, cnt) : nullptr;
}
static int WINAPI XpInetPtonW(int af, PCWSTR src, void* dst) {
    if (!src || !dst) return -1;
    char tmp[128] = {};
    int n = WideCharToMultiByte(CP_ACP, 0, src, -1, tmp, sizeof(tmp), nullptr, nullptr);
    if (n <= 0) return 0;
    return XpInetPtonA(af, tmp, dst);
}
static PCWSTR WINAPI XpInetNtopW(int af, const void* src, PWSTR dst, size_t cnt) {
    if (!src || !dst || cnt == 0) return nullptr;
    char tmp[128] = {};
    if (!XpInetNtopA(af, src, tmp, sizeof(tmp))) return nullptr;
    int n = MultiByteToWideChar(CP_ACP, 0, tmp, -1, dst, (int)cnt);
    return n > 0 ? dst : nullptr;
}
#define inet_pton XpInetPtonA
#define inet_ntop XpInetNtopA
#define InetPtonW XpInetPtonW
#define InetNtopW XpInetNtopW

// ---- 7. msvcrt.dll XP-safe *_s wrappers (XP's msvcrt.dll lacks *_s exports!)
static inline int XpSnprintfS(char* dst, size_t sz, size_t maxCount, const char* fmt, ...) {
    if (!dst || sz == 0) return -1;
    va_list ap; va_start(ap, fmt);
    size_t cap = (maxCount == (size_t)-1 || maxCount >= sz) ? sz - 1 : maxCount;
    int r = _vsnprintf(dst, cap, fmt, ap);
    va_end(ap);
    dst[cap] = 0;
    return r;
}
static inline int XpVswprintfS(wchar_t* dst, size_t sz, const wchar_t* fmt, va_list ap) {
    if (!dst || sz == 0) return -1;
    int r = _vsnwprintf(dst, sz - 1, fmt, ap);
    dst[sz - 1] = 0;
    return r;
}
static inline int XpSwprintfS(wchar_t* dst, size_t sz, const wchar_t* fmt, ...) {
    if (!dst || sz == 0) return -1;
    va_list ap; va_start(ap, fmt);
    int r = _vsnwprintf(dst, sz - 1, fmt, ap);
    va_end(ap);
    dst[sz - 1] = 0;
    return r;
}
template <size_t N>
static inline int XpSwprintfS(wchar_t (&dst)[N], const wchar_t* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int r = _vsnwprintf(dst, N - 1, fmt, ap);
    va_end(ap);
    dst[N - 1] = 0;
    return r;
}
static inline int XpWcscpyS(wchar_t* dst, size_t sz, const wchar_t* src) {
    if (!dst || sz == 0) return 22;
    if (!src) { dst[0] = 0; return 22; }
    wcsncpy(dst, src, sz - 1);
    dst[sz - 1] = 0;
    return 0;
}
template <size_t N>
static inline int XpWcscpyS(wchar_t (&dst)[N], const wchar_t* src) { return XpWcscpyS(dst, N, src); }

static inline int XpWcscatS(wchar_t* dst, size_t sz, const wchar_t* src) {
    if (!dst || sz == 0 || !src) return 22;
    size_t cur = wcslen(dst);
    if (cur >= sz - 1) return 34;
    wcsncpy(dst + cur, src, sz - 1 - cur);
    dst[sz - 1] = 0;
    return 0;
}
template <size_t N>
static inline int XpWcscatS(wchar_t (&dst)[N], const wchar_t* src) { return XpWcscatS(dst, N, src); }

static inline int XpWcsncpyS(wchar_t* dst, size_t sz, const wchar_t* src, size_t cnt) {
    if (!dst || sz == 0) return 22;
    if (!src) { dst[0] = 0; return 22; }
    size_t n = (cnt == (size_t)-1 || cnt >= sz) ? sz - 1 : cnt;
    wcsncpy(dst, src, n);
    dst[n] = 0;
    return 0;
}
template <size_t N>
static inline int XpWcsncpyS(wchar_t (&dst)[N], const wchar_t* src, size_t cnt) { return XpWcsncpyS(dst, N, src, cnt); }

static inline int XpWfopenS(FILE** pf, const wchar_t* path, const wchar_t* mode) {
    if (!pf) return 22;
    *pf = _wfopen(path, mode);
    return *pf ? 0 : 2;
}
#define _snprintf_s XpSnprintfS
#define vswprintf_s XpVswprintfS
#define swprintf_s  XpSwprintfS
#define wcscpy_s    XpWcscpyS
#define wcscat_s    XpWcscatS
#define wcsncpy_s   XpWcsncpyS
#define _wfopen_s   XpWfopenS
#define sscanf_s    sscanf
#define swscanf_s   swscanf

#endif // STAR_XP
