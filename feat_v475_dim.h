#pragma once
// ---- 4.75.0: Dim inactive windows (per-window, distinct from the :spotlight overlay) ----
// Every visible top-level window that is not the foreground window is faded to a
// configurable opacity (default 75%, i.e. 25% dim) after it loses foreground
// (default delay 0 ms once enabled; configurable), and restored instantly when it
// becomes foreground again. Original style/alpha state is tracked per window and
// restored exactly; windows we cannot safely restore are never touched:
//   - already layered with alpha < 255 or a colour key (their own transparency)
//   - windows StarDesktop's WinFx / window rules already made transparent
//   - StarDesktop's own windows, desktop/taskbar/Start/search/shell surfaces,
//     tool windows, cloaked windows, minimized/hidden windows, fullscreen windows
//   - elevated windows whose style we cannot change (UIPI) fail gracefully
// Clean restore of every tracked window happens on feature-off and on shell exit.
// Command: :dimwindows on|off|toggle|status|<seconds>s|<percent>%   (alias :diminactive)
// Registry: HKCU\Software\StarDesktop  DimWindows (0 = off by default since 4.79.0;
//           an explicit DimWindows=1 opt-in is preserved), DimWindowsDelayMs (0),
//           DimWindowsOpacityPct (75)

static bool WinFxHasOpacity(HWND w);   // defined with WinFx in main.cpp (window-rules opacity)

struct DimWinState {
    HWND w = nullptr;
    DWORD pid = 0;
    bool addedLayer = false;      // we added WS_EX_LAYERED (restore removes it)
    BYTE origAlpha = 255;         // alpha before we touched it (layered windows)
    DWORD origFlags = 0;          // LWA_* flags before we touched it
    COLORREF origKey = 0;
    int curAlpha = 255;           // alpha we last applied (fade animation)
    int targetAlpha = 255;
    ULONGLONG inactiveSince = 0;  // tick when it stopped being foreground (0 = foreground)
    bool dimmed = false;
};

static bool g_dimWinOn = false;   // 4.79.0: off by default (explicit DimWindows=1 still honoured)
static int g_dimWinDelayMs = 0;          // 0 = dim immediately once the feature is enabled
static int g_dimWinOpacityPct = 75;      // inactive windows fade to 75% opacity
static std::vector<DimWinState> g_dimWins;
static HWND g_dimWinMsgWnd = nullptr;    // message-only window owning the timers
static HWINEVENTHOOK g_dimWinHook = nullptr;
static bool g_dimWinLoaded = false;
static bool g_dimWinPausedByPeek = false; // 4.82.1: pause dim sweep while Aero Peek owns foreign window alpha

static const wchar_t* CLS_DIMWIN = L"StarDesktopDimWindows";

// Pure helpers (self-tested): parse ":dimwindows" arguments and decide dimming.
static int DimWinClampOpacityPct(int pct) { return pct < 10 ? 10 : (pct > 100 ? 100 : pct); }
static int DimWinClampDelayMs(int ms) { return ms < 0 ? 0 : (ms > 60000 ? 60000 : ms); }
static int DimWinTargetAlpha(int opacityPct) { return DimWinClampOpacityPct(opacityPct) * 255 / 100; }
// Returns: 1 = turn on, 0 = turn off, 2 = toggle, 3 = status, 4 = set delay, 5 = set opacity, -1 = unknown.
// value receives ms for delay, pct for opacity.
static int DimWinParseArg(const std::wstring& argIn, int& value) {
    value = 0;
    std::wstring a = Lower(Trim(argIn));
    if (a.empty() || a == L"toggle") return 2;
    if (a == L"on" || a == L"1" || a == L"enable") return 1;
    if (a == L"off" || a == L"0" || a == L"disable") return 0;
    if (a == L"status" || a == L"?") return 3;
    if (a.size() > 1 && a.back() == L'%') {          // "60%" = inactive opacity percent
        value = DimWinClampOpacityPct(_wtoi(a.c_str()));
        return 5;
    }
    if (a.size() > 2 && a.compare(a.size() - 2, 2, L"ms") == 0) {
        value = DimWinClampDelayMs(_wtoi(a.c_str()));
        return 4;
    }
    if (a.size() > 1 && a.back() == L's') {          // "3s" / "0s" = delay seconds
        double secs = wcstod(a.c_str(), nullptr);
        value = DimWinClampDelayMs((int)(secs * 1000.0 + 0.5));
        return 4;
    }
    // Bare number = delay in seconds (":dimwindows 0" handled above as off only for exact "0";
    // use "0s" for immediate). Anything else is unknown.
    wchar_t* end = nullptr;
    double v = wcstod(a.c_str(), &end);
    if (end && *end == 0 && end != a.c_str()) { value = DimWinClampDelayMs((int)(v * 1000.0 + 0.5)); return 4; }
    return -1;
}
// Pure decision: should this window be dimmed right now?
static bool DimWinShouldDim(bool featureOn, bool isForeground, ULONGLONG inactiveSince,
                            ULONGLONG now, int delayMs) {
    if (!featureOn || isForeground) return false;
    if (delayMs <= 0) return true;                       // immediate once enabled
    if (inactiveSince == 0) return false;
    return now - inactiveSince >= (ULONGLONG)delayMs;
}

static void DimWinLoadSettings() {
    if (g_dimWinLoaded) return;
    g_dimWinLoaded = true;
    g_dimWinOn = RegGetDword(L"DimWindows", 0) != 0;   // 4.79.0: absent value = off; explicit 1 stays on
    g_dimWinDelayMs = DimWinClampDelayMs((int)RegGetDword(L"DimWindowsDelayMs", 0));
    g_dimWinOpacityPct = DimWinClampOpacityPct((int)RegGetDword(L"DimWindowsOpacityPct", 75));
}
static void DimWinSaveSettings() {
    RegSetDword(L"DimWindows", g_dimWinOn ? 1 : 0);
    RegSetDword(L"DimWindowsDelayMs", (DWORD)g_dimWinDelayMs);
    RegSetDword(L"DimWindowsOpacityPct", (DWORD)g_dimWinOpacityPct);
}

static DimWinState* DimWinFind(HWND w) {
    for (auto& s : g_dimWins) if (s.w == w) return &s;
    return nullptr;
}

static bool DimWinClassExempt(const wchar_t* cls) {
    static const wchar_t* kExempt[] = {
        L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"Progman", L"WorkerW",
        L"Windows.UI.Core.CoreWindow",               // Start / Search / Action Center hosts
        L"ShellExperienceHost", L"SearchHost", L"SearchUI", L"StartMenuExperienceHost",
        L"Shell_InputSwitchTopLevelWindow", L"MultitaskingViewFrame",
        L"NotifyIconOverflowWindow", L"TopLevelWindowForOverflowXamlIsland",
        L"Xaml_WindowedPopupClass", L"ForegroundStaging", L"Shell_Dialog",
        L"DV2ControlHost", L"MsgrIMEWindowClass", L"IME", L"Default IME",
    };
    for (const wchar_t* e : kExempt) if (_wcsicmp(cls, e) == 0) return true;
    return false;
}

static bool DimWinIsFullscreen(HWND w) {
    RECT r = {};
    if (!GetWindowRect(w, &r)) return false;
    HMONITOR mon = MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) };
    if (!mon || !GetMonitorInfoW(mon, &mi)) return false;
    return r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top &&
           r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom;
}

// Can we dim this window and restore it exactly later?
static bool DimWinEligible(HWND w, const DimWinState* tracked = nullptr) {   // 4.78.1 tracked: our own dim must not self-exempt
    if (!w || !IsWindow(w) || !IsWindowVisible(w) || IsIconic(w)) return false;
    if (GetAncestor(w, GA_ROOT) != w) return false;                 // top-level only
    DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId()) return false;                 // our own windows
    if (w == g_desktop || w == g_taskbar || w == g_menuWnd ||
        w == GetShellWindow() || w == GetDesktopWindow()) return false;
    LONG_PTR style = GetWindowLongPtrW(w, GWL_STYLE);
    LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
    if (style & WS_CHILD) return false;
    if (ex & WS_EX_TOOLWINDOW) return false;                        // palettes / overlays
    if (ex & WS_EX_NOACTIVATE) return false;                        // overlays, toasts
    wchar_t cls[128] = {};
    GetClassNameW(w, cls, 128);
    if (DimWinClassExempt(cls)) return false;
    if (WinFxHasOpacity(w)) return false;                           // rules/WinFx own its alpha
    int cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(w, 14 /*DWMWA_CLOAKED*/, &cloaked, sizeof(cloaked))) && cloaked)
        return false;
    if (DimWinIsFullscreen(w)) return false;
    if (ex & WS_EX_LAYERED) {
        COLORREF key = 0; BYTE alpha = 255; DWORD flags = 0;
        if (!GetLayeredWindowAttributes(w, &key, &alpha, &flags)) return false;
        if (flags & LWA_COLORKEY) return false;                     // colour-keyed: don't clobber
        // 4.78.1 CRITICAL: alpha WE set while dimming is not "theirs" - without
        // this the 1 s sweep restored every dimmed window and the next sweep
        // re-dimmed it: a 191<->255 pulse on a ~2 s cycle, forever (the flicker).
        bool ours = tracked && tracked->dimmed && (int)alpha == tracked->curAlpha;
        if ((flags & LWA_ALPHA) && alpha < 255 && !ours) return false;   // already transparent: theirs
    }
    return true;
}

static bool DimWinApplyAlpha(DimWinState& s, int alpha) {
    if (!IsWindow(s.w)) return false;
    // 4.78.1: no alpha churn when already at the target on a layered window.
    if (!FlickerAlphaShouldApply(s.curAlpha, alpha,
            (GetWindowLongPtrW(s.w, GWL_EXSTYLE) & WS_EX_LAYERED) != 0)) return true;
    LONG_PTR ex = GetWindowLongPtrW(s.w, GWL_EXSTYLE);
    if (!(ex & WS_EX_LAYERED)) {
        SetLastError(0);
        LONG_PTR prev = SetWindowLongPtrW(s.w, GWL_EXSTYLE, ex | WS_EX_LAYERED);
        if (prev == 0 && GetLastError() != 0) return false;         // elevated (UIPI): skip
        s.addedLayer = true;
        s.origAlpha = 255; s.origFlags = 0; s.origKey = 0;
    }
    if (!SetLayeredWindowAttributes(s.w, 0, (BYTE)alpha, LWA_ALPHA)) {
        if (s.addedLayer) {                                         // roll back the style bit
            SetWindowLongPtrW(s.w, GWL_EXSTYLE, GetWindowLongPtrW(s.w, GWL_EXSTYLE) & ~WS_EX_LAYERED);
            s.addedLayer = false;
        }
        return false;
    }
    s.curAlpha = alpha;
    return true;
}

// 4.78.1 flicker: foreground restore used to REMOVE WS_EX_LAYERED with
// SWP_FRAMECHANGED, and the next dim re-added it - a DWM recomposition
// flicker on every alt-tab. Restore now only returns alpha to the original
// value and KEEPS the layer bit we added; exact style restore happens in
// DimWinRestoreExact (feature off / shell exit / persisted cleanup).
static void DimWinRestoreOne(DimWinState& s) {
    if (!IsWindow(s.w)) { s.dimmed = false; s.curAlpha = 255; return; }
    int want = s.addedLayer ? 255 : (s.origFlags ? (int)s.origAlpha : 255);
    if (FlickerAlphaShouldApply(s.curAlpha, want, true)) {
        if (!s.addedLayer && s.origFlags)
            SetLayeredWindowAttributes(s.w, s.origKey, s.origAlpha, s.origFlags);
        else
            SetLayeredWindowAttributes(s.w, 0, (BYTE)want, LWA_ALPHA);
    }
    s.dimmed = false;
    s.curAlpha = want;
    s.targetAlpha = 255;
}
static void DimWinRestoreExact(DimWinState& s) {
    if (!IsWindow(s.w)) { s.dimmed = false; s.curAlpha = 255; s.addedLayer = false; return; }
    if (s.addedLayer) {
        LONG_PTR ex = GetWindowLongPtrW(s.w, GWL_EXSTYLE);
        SetWindowLongPtrW(s.w, GWL_EXSTYLE, ex & ~WS_EX_LAYERED);
        SetWindowPos(s.w, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_ASYNCWINDOWPOS);
        s.addedLayer = false;
    } else if (s.origFlags) {
        SetLayeredWindowAttributes(s.w, s.origKey, s.origAlpha, s.origFlags);
    } else {
        SetLayeredWindowAttributes(s.w, 0, 255, LWA_ALPHA);
    }
    s.dimmed = false;
    s.curAlpha = 255;
    s.targetAlpha = 255;
}

// 4.76.0: persist the dimmed-window list so a force-kill (e.g. installer
// upgrade) never strands dimmed windows: the next launch restores them first.
static std::wstring DimWinSerialize(const std::vector<DimWinState>& wins) {
    std::wstring out;
    wchar_t buf[96];
    for (const auto& s : wins) {
        if (!s.dimmed && !s.addedLayer) continue;
        swprintf_s(buf, L"%llx:%lx:%d:%d:%lu:%lx;",
                   (unsigned long long)(uintptr_t)s.w, (unsigned long)s.pid,
                   s.addedLayer ? 1 : 0, (int)s.origAlpha,
                   (unsigned long)s.origFlags, (unsigned long)s.origKey);
        out += buf;
    }
    return out;
}
static std::vector<DimWinState> DimWinParse(const std::wstring& text) {
    std::vector<DimWinState> out;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t semi = text.find(L';', pos);
        std::wstring rec = text.substr(pos, semi == std::wstring::npos ? std::wstring::npos : semi - pos);
        unsigned long long hwnd = 0; unsigned long pid = 0, flags = 0, key = 0;
        int added = 0, alpha = 255;
        if (swscanf_s(rec.c_str(), L"%llx:%lx:%d:%d:%lu:%lx", &hwnd, &pid, &added, &alpha, &flags, &key) == 6 && hwnd) {
            DimWinState s;
            s.w = (HWND)(uintptr_t)hwnd; s.pid = (DWORD)pid;
            s.addedLayer = added != 0; s.origAlpha = (BYTE)alpha;
            s.origFlags = (DWORD)flags; s.origKey = (COLORREF)key;
            s.dimmed = true;
            out.push_back(s);
        }
        if (semi == std::wstring::npos) break;
        pos = semi + 1;
    }
    return out;
}
static std::wstring g_dimWinPersistedSig;
static void DimWinPersist() {
    std::wstring sig = DimWinSerialize(g_dimWins);
    if (sig == g_dimWinPersistedSig) return;
    g_dimWinPersistedSig = sig;
    RegSetStr(L"DimmedWindows", sig);
}
static void DimWinRestorePersisted() {
    std::wstring text = RegGetStr(L"DimmedWindows");
    if (text.empty()) return;
    RegSetStr(L"DimmedWindows", L"");
    g_dimWinPersistedSig.clear();
    for (auto& s : DimWinParse(text)) {
        if (!IsWindow(s.w)) continue;
        DWORD pid = 0; GetWindowThreadProcessId(s.w, &pid);
        if (pid != s.pid) continue;              // HWND reused by another process
        DimWinRestoreExact(s);
    }
}
static void DimWinRestoreAll() {
    for (auto& s : g_dimWins) if (s.dimmed || s.addedLayer) DimWinRestoreExact(s);
    g_dimWins.clear();
    DimWinPersist();
}

static BOOL CALLBACK DimWinEnumProc(HWND w, LPARAM lp) {
    std::vector<HWND>* out = (std::vector<HWND>*)lp;
    out->push_back(w);
    return TRUE;
}

// One sweep: restore the foreground window instantly, dim (or schedule) the rest,
// prune dead windows. Runs on the UI thread (hook + 1 s sweep timer).
static void DimWinSweep() {
    DimWinLoadSettings();
    if (!g_dimWinOn || g_dimWinPausedByPeek) return;
    HWND fg = GetForegroundWindow();
    HWND fgRoot = fg ? GetAncestor(fg, GA_ROOT) : nullptr;
    ULONGLONG now = GetTickCount64();
    int target = DimWinTargetAlpha(g_dimWinOpacityPct);

    std::vector<HWND> wins;
    EnumWindows(DimWinEnumProc, (LPARAM)&wins);

    for (auto it = g_dimWins.begin(); it != g_dimWins.end();) {
        if (!IsWindow(it->w)) it = g_dimWins.erase(it);
        else ++it;
    }

    bool needFadeTimer = false;
    for (HWND w : wins) {
        bool isFg = (w == fg || w == fgRoot);
        DimWinState* s = DimWinFind(w);
        if (isFg) {
            if (s) {
                s->inactiveSince = 0;
                if (s->dimmed) DimWinRestoreOne(*s);                // instant restore
            }
            continue;
        }
        if (!DimWinEligible(w, s)) {
            if (s && s->dimmed) DimWinRestoreOne(*s);               // became exempt/fullscreen
            continue;
        }
        if (!s) {
            DimWinState ns; ns.w = w;
            GetWindowThreadProcessId(w, &ns.pid);
            ns.inactiveSince = now;
            // Capture original layered state before touching anything.
            LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
            if (ex & WS_EX_LAYERED) {
                GetLayeredWindowAttributes(w, &ns.origKey, &ns.origAlpha, &ns.origFlags);
            }
            g_dimWins.push_back(ns);
            s = &g_dimWins.back();
        }
        if (s->inactiveSince == 0) s->inactiveSince = now;
        if (DimWinShouldDim(true, false, s->inactiveSince, now, g_dimWinDelayMs)) {
            s->targetAlpha = target;
            if (!s->dimmed) {
                // Fade in over ~180 ms unless the target is already reached.
                int start = s->curAlpha;
                if (DimWinApplyAlpha(*s, start)) {
                    s->dimmed = true;
                    if (start != target) needFadeTimer = true;
                } else {
                    s->inactiveSince = now;                          // retry later (elevated etc.)
                }
            } else if (s->curAlpha != target) {
                needFadeTimer = true;
            }
        }
    }
    if (needFadeTimer && g_dimWinMsgWnd) SetTimer(g_dimWinMsgWnd, 2, 16, nullptr);
    if (g_dimWinMsgWnd) SetTimer(g_dimWinMsgWnd, 1, 1000, nullptr);  // keep sweep alive
    DimWinPersist();
}

// Fade animation step (16 ms timer): move every dimmed window toward its target.
static void DimWinFadeTick() {
    bool more = false;
    for (auto& s : g_dimWins) {
        if (!s.dimmed || s.curAlpha == s.targetAlpha) continue;
        int step = (s.targetAlpha - s.curAlpha) / 3;
        if (step == 0) step = s.targetAlpha > s.curAlpha ? 1 : -1;
        int next = s.curAlpha + step;
        if ((step < 0 && next < s.targetAlpha) || (step > 0 && next > s.targetAlpha)) next = s.targetAlpha;
        if (DimWinApplyAlpha(s, next) && next != s.targetAlpha) more = true;
    }
    if (!more && g_dimWinMsgWnd) KillTimer(g_dimWinMsgWnd, 2);
}

static void CALLBACK DimWinEventProc(HWINEVENTHOOK, DWORD event, HWND hwnd,
                                     LONG idObject, LONG, DWORD, DWORD) {
    if (event == EVENT_SYSTEM_FOREGROUND && idObject == OBJID_WINDOW && hwnd) {
        // Restore the new foreground window instantly, then sweep (delay 0 dims the rest now).
        DimWinState* s = DimWinFind(GetAncestor(hwnd, GA_ROOT));
        if (s && s->dimmed) DimWinRestoreOne(*s);
        if (s) s->inactiveSince = 0;
        DimWinSweep();
    }
}

static LRESULT CALLBACK DimWinMsgProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_TIMER) {
        if (w == 1) DimWinSweep();
        else if (w == 2) DimWinFadeTick();
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void DimWinStart() {
    DimWinLoadSettings();
    DimWinRestorePersisted();   // undo a previous force-killed instance's dimming
    if (!g_dimWinOn) return;
    if (!g_dimWinMsgWnd) {
        WNDCLASSEXW wc = { sizeof(wc), 0, DimWinMsgProc, 0, 0, g_inst, nullptr, nullptr, nullptr, nullptr, CLS_DIMWIN, nullptr };
        RegisterClassExW(&wc);
        g_dimWinMsgWnd = CreateWindowExW(0, CLS_DIMWIN, L"", 0, 0, 0, 0, 0,
                                         HWND_MESSAGE, nullptr, g_inst, nullptr);
    }
    if (!g_dimWinHook) {
        g_dimWinHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
                                       nullptr, DimWinEventProc, 0, 0,
                                       WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    if (g_dimWinMsgWnd) SetTimer(g_dimWinMsgWnd, 1, 1000, nullptr);
    DimWinSweep();
}

static void DimWinStop(bool restore = true) {
    if (g_dimWinHook) { UnhookWinEvent(g_dimWinHook); g_dimWinHook = nullptr; }
    if (g_dimWinMsgWnd) {
        KillTimer(g_dimWinMsgWnd, 1);
        KillTimer(g_dimWinMsgWnd, 2);
    }
    if (restore) DimWinRestoreAll();
}

static void DimWinSetOn(bool on) {
    DimWinLoadSettings();
    g_dimWinOn = on;
    DimWinSaveSettings();
    if (on) DimWinStart();
    else DimWinStop(true);
}

static std::wstring DimWinStatusText() {
    DimWinLoadSettings();
    if (!g_dimWinOn) return L"Dim inactive windows is OFF (:dimwindows on to enable).";
    std::wstring delay = g_dimWinDelayMs == 0 ? L"immediately"
        : L"after " + std::to_wstring(g_dimWinDelayMs) + L" ms";
    return L"Dim inactive windows ON: inactive windows fade to " +
           std::to_wstring(g_dimWinOpacityPct) + L"% opacity " + delay +
           L" (:dimwindows off to disable, :dimwindows 60% / :dimwindows 3s to adjust).";
}
