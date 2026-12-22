#pragma once
// ---- 4.81.0 slice A: macOS theme -> functional (menu bar, Genie, Spotlight) ----
// Included right after feat_v480_themes.h (main.cpp ~26170, before
// feat_v479_settings.h). Everything here is gated on the macOS era themes
// (g_themeStartStyle == 3, i.e. macos-light / macos-dark); in every other
// theme the entry points return false / do nothing and the existing
// behaviour is untouched. Clean-room: procedural painting, star glyph, no
// Apple bitmaps, logos or code.
//
// Honest limits (also in the UI labels where it matters):
//  * The menu bar drives StarDesktop + best-effort window/edit actions on
//    the foreground app. It does NOT read or drive the foreground app's own
//    menus (Windows gives a shell no such API); Edit items send the real
//    Ctrl+Z/X/C/V/A/F/Y keys to that app, which may ignore them.
//  * "Hide" is minimize (Windows has no per-app hide); "Quit" posts
//    WM_CLOSE to the foreground window (the app may prompt or refuse).
//  * Genie is a snapshot warp (PrintWindow, BitBlt fallback). Elevated,
//    fullscreen, DRM/black or snapshot-failing windows minimize normally,
//    immediately - the animation never blocks the minimize.
//  * Spotlight reuses the launcher search engine (g_query / g_results /
//    UpdateResults / ActivateResult), so results, ":" commands, "=" math
//    and async file hits are the real ones; only the presentation is a pill.
//
// ============================ PARENT INTEGRATION ============================
// 1) Include (after the 4.80 line, before the 4.79 settings line):
//      #include "feat_v481_macos.h"   // 4.81.0 macOS menu bar / Genie / Spotlight
//
// 2) BarProc mouse-down (authentic mac press-drag-release; do NOT also hook
//    mouse-up). In BarProcImpl WM_LBUTTONDOWN, after the BarEdgeHit resize
//    check and before "g_tipDead = g_tipKey;":
//      if (MacBarClick(h, x, (short)HIWORD(l))) return 0;   // 4.81.0 mac menu bar
//    Returns false outside the mac themes / outside the label rects, so the
//    existing start-menu click (WM_LBUTTONUP start-rect check) still works
//    for the empty part of the 500px menu-bar slot. Also add, anywhere in
//    BarProcImpl's switch (Edit-menu key delivery, posted after the popup):
//      case WM_APP_MACEDIT: MacEditFlush(); return 0;       // 4.81.0
//
// 2b) Forward declarations for call sites above the include point
//    (ActivateBtn ~2495, ToggleLauncher ~12236). Add near the ToggleDock
//    declaration (~340); the definitions are in this header:
//      static bool MacMinimizeWindow(HWND w);    // 4.81.0
//      static bool MacRestoreWindow(HWND w);     // 4.81.0
//      static bool MacSpotlightToggle();         // 4.81.0
//
// 3) Minimize/restore hooks. Where StarDesktop itself minimizes or restores
//    a window and you want the Genie (ActivateBtn's two SW_MINIMIZE sites,
//    group-cycle minimize, dock click): replace
//      ShowWindow(t, SW_MINIMIZE);   ->   MacMinimizeWindow(t);
//      ActivateWindow(t);            ->   MacRestoreWindow(t);  // iconic: reverse Genie if a snapshot is cached, else ActivateWindow
//    Both fall back to the plain call when the theme/setting/motion checks
//    say no, so they are safe to use unconditionally. For minimizes that
//    StarDesktop does not initiate (titlebar button, Win+Down, other apps),
//    call once at startup / shutdown (next to GenieInit/GenieDone):
//      MacGenieInit();   ...   MacGenieDone();
//    REQUIRED, to avoid a double animation with the 4.47.0 DWM Genie: gate
//    the old one off while this one owns the mac themes. First line of
//    GenieStart (main.cpp ~34624):
//      if (MacThemeActive() && MacGenieEnabled()) return;   // 4.81.0: mac Genie owns it
//    (In non-mac themes the 4.47 animation keeps working exactly as before.)
//
// 4) Dock-icon target (REQUIRED paste; the dock internals are defined below
//    this include point, so this header only declares the helper). Paste
//    right after FillMinRect (main.cpp ~34536). Dock-first (FillMinRect is
//    taskbar-first, which in a mac theme would fly to the top bar), and it
//    fixes FillMinRect's latent bug of reading DockItemRect through
//    g_dockCur instead of the dock being scanned:
//      static bool MacDockIconRectFor(HWND target, RECT* out) {   // 4.81.0
//          if (!target || !out) return false;
//          std::wstring exe = Lower(ExeOfWindow(target));
//          int save = g_dockCur;
//          for (int di = 0; di < (int)g_docks.size(); ++di) {
//              const DockInst& d = g_docks[(size_t)di];
//              if (!d.wnd || !IsWindowVisible(d.wnd)) continue;
//              for (int i = 0; i < (int)d.items.size(); ++i) {
//                  if (d.items[i].kind != DK_APP) continue;
//                  std::wstring b = DockBase(d.items[i].ref);
//                  if (b.empty() || exe.find(b) == std::wstring::npos) continue;
//                  g_dockCur = di;
//                  RECT ir = DockItemRect(i);
//                  g_dockCur = save;
//                  POINT a = { ir.left, ir.top }, c = { ir.right, ir.bottom };
//                  ClientToScreen(d.wnd, &a); ClientToScreen(d.wnd, &c);
//                  *out = { a.x, a.y, c.x, c.y };
//                  return true;
//              }
//          }
//          g_dockCur = save;
//          return false;
//      }
//    Without this paste the link fails on MacDockIconRectFor - deliberate:
//    a silent bottom-centre fallback would hide a missed integration step.
//    (At runtime, a window with no dock icon still falls back gracefully.)
//
// 5) Launcher hook (Spotlight pill instead of the launcher panel in mac
//    themes). ToggleLauncher (main.cpp ~12236) becomes:
//      static void ToggleLauncher() {  // Alt+Space, Win+S
//          if (MacSpotlightToggle()) return;   // 4.81.0: mac pill (false = not mac / setting off)
//          ... existing body ...
//      }
//    MacSpotlightToggle returns true only when it showed/hid the pill.
//    Optional: same one-liner at the top of ToggleMenu's open path if the
//    star/app-name click should also be Spotlight (default: no - the star
//    menu already has Search, and the empty menu-bar area opens Start).
//
// 6) Self-test: call V481MacSelfTest() from RunSelfTest (pure logic, no GUI;
//    STCheck/STAdd are forward-declared below, defined ~37815).
//
// 7) Optional paint alignment: BarRender's mac branch (~34972) paints the
//    app window TITLE in the app slot and the five labels as one string.
//    MacBarClick measures that exact string, so hit rects already line up.
//    If you later paint per-label, use MacMenuLabelRects(bar) for both
//    paint and hit-test, and MacForegroundAppName() for the app slot
//    (exe name, like macOS, instead of the window title).
//
// Settings (registry, HKCU\Software\StarDesktop; parent adds UI rows):
//   MacMenuBar       DWORD, absent = on in mac themes. 0 = menu labels are
//                    presentation only again (clicks fall through to Start).
//                    UI: Personalize > Era theme area, toggle
//                    "macOS menu bar menus (star / File / Edit / ...)".
//   MacGenie         DWORD, absent = ON in mac themes, off elsewhere.
//                    Explicit 0/1 wins in every theme (1 outside mac themes
//                    still does nothing: MacMinimizeWindow is mac-gated;
//                    say so in the row hint). UI toggle next to MacMenuBar:
//                    "Genie minimize into the Dock".
//   MacGenieMs       DWORD, default 350, clamped 120..900. No UI row needed
//                    (advanced); a cycle row 250/350/500 if wanted.
//   MacSpotlightPill DWORD, absent = on in mac themes. 0 = Alt+Space keeps
//                    the launcher panel. UI toggle: "Spotlight search pill".
//   (Existing Animations=0 or Windows client-area animation off already
//    disables the Genie - reduced motion needs no new setting.)
// ============================================================================

// ---- forward declarations -------------------------------------------------
static void STAdd(const std::wstring& s);                                   // defined ~37815
static void STCheck(bool ok, const std::wstring& what, const std::wstring& detail);
static bool MacDockIconRectFor(HWND target, RECT* out);                     // parent paste, see (4) above
static const UINT WM_APP_MACEDIT = WM_APP + 481;                            // BarProc: deliver a pending Edit key

// ---- theme / setting gates ------------------------------------------------
static bool MacThemeActive() { return g_themeStartStyle == 3; }             // macos-light / macos-dark
static bool MacIsDark() {
    return g_themeId >= 0 && g_themeId < ThemeCount() &&
           std::wstring(g_eraThemes[g_themeId].key) == L"macos-dark";
}
// Pure default rule, self-tested: an explicit registry value (0/1) always
// wins; absent (sentinel 2) means "on only in a mac theme".
static bool MacSettingDefaultOn(bool macTheme, DWORD regVal) {
    if (regVal == 0) return false;
    if (regVal == 1) return true;
    return macTheme;
}
static bool MacMenuBarEnabled()  { return MacThemeActive() && MacSettingDefaultOn(true, RegGetDword(L"MacMenuBar", 2)); }
static bool MacGenieEnabled()    { return MacSettingDefaultOn(MacThemeActive(), RegGetDword(L"MacGenie", 2)); }
static bool MacSpotlightEnabled(){ return MacThemeActive() && MacSettingDefaultOn(true, RegGetDword(L"MacSpotlightPill", 2)); }
static int  MacGenieMs() {
    int ms = (int)RegGetDword(L"MacGenieMs", 350);
    return ms < 120 ? 120 : (ms > 900 ? 900 : ms);
}
// Reduced motion: StarDesktop's own Animations switch, or Windows'
// "animate controls and elements inside windows" (client-area animation).
static bool MacReducedMotion() {
    if (!g_anim) return true;
    BOOL on = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0) && !on) return true;
    return false;
}

// ---- pure geometry (no GUI; exercised by V481MacSelfTest) -----------------
static double MacClamp01(double v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
static double MacSmooth(double v) { v = MacClamp01(v); return v * v * (3.0 - 2.0 * v); }
static int MacLerpI(int a, int b, double t) { return (int)floor(a + (b - a) * t + 0.5); }   // exact at t=0/1, any sign

// Menu-bar labels, in paint order. The painted layout (BarRender ~34972) is:
// star glyph in [sx+6, sx+28), app name in [sx+32, sx+182), then the single
// string "File    Edit    View    Window    Help" starting at sx+190.
// There are no per-label rects in 4.80, so hit rects are computed from the
// measured label widths: each label owns its glyphs plus half the gap on
// either side. widths[]/gap come from measuring that exact string (below);
// the pure function is what the self-test pins down.
enum { MAC_M_STAR = 0, MAC_M_APP, MAC_M_FILE, MAC_M_EDIT, MAC_M_VIEW, MAC_M_WINDOW, MAC_M_HELP, MAC_M_N };
static const wchar_t* MacMenuLabel(int i) {
    static const wchar_t* n[MAC_M_N] = { L"\u2605", L"", L"File", L"Edit", L"View", L"Window", L"Help" };
    return (i >= 0 && i < MAC_M_N) ? n[i] : L"";
}
// widths: measured px of File/Edit/View/Window/Help; gap: measured px of the
// 4-space separator. sx: g_startRect.left. h: bar height. All client coords.
static void MacMenuRectsFromWidths(int sx, int h, const int widths[5], int gap, RECT out[MAC_M_N]) {
    out[MAC_M_STAR] = { sx, 0, sx + 30, h };                                // star slot incl. its padding
    out[MAC_M_APP]  = { sx + 30, 0, sx + 190, h };                          // whole painted app slot (title ellipsizes inside it)
    int x = sx + 190;
    for (int i = 0; i < 5; ++i) {
        int w = widths[i] > 4 ? widths[i] : 4;
        out[MAC_M_FILE + i] = { x - gap / 2, 0, x + w + gap / 2, h };
        x += w + gap;
    }
    out[MAC_M_FILE].left = sx + 190;                                        // no dead strip between app slot and File
}
static int MacMenuHit(const RECT rects[MAC_M_N], int x, int y) {
    for (int i = 0; i < MAC_M_N; ++i)
        if (x >= rects[i].left && x < rects[i].right && y >= rects[i].top && y < rects[i].bottom) return i;
    return -1;
}

// Genie warp: horizontal slice k of n of the window image, at time t
// (0..1). Slices nearer the Dock start moving first (delay), each slice's
// left/right edges funnel into the dock icon rect while its top/bottom
// compress into the matching band of that rect, so t=0 tiles the window
// rect exactly and t=1 is the whole image squeezed into the dock icon.
// A small sinusoidal bow bends the funnel sideways (the classic genie
// curve). Restore runs the same geometry backwards. Screen coordinates.
struct MacQuad { POINT p[4]; };                                             // TL, TR, BR, BL
// Returns the slice's "suck amount": 0 = at the window rect, 1 = inside the
// dock icon. Minimizing runs 0->1 with the dock-nearest slices leading;
// restoring runs 1->0 with the far slices emerging first (the funnel
// inverts), so both endpoints are exact in both directions.
static double MacGenieSliceEase(double t, int k, int n, bool minimizing, bool dockBelow) {
    if (n < 1) n = 1;
    double frac = n > 1 ? (double)k / (n - 1) : 0.0;                       // 0 top slice, 1 bottom slice
    double nearDock = dockBelow ? frac : 1.0 - frac;                            // 1 = nearest the dock
    const double maxDelay = 0.35;
    if (minimizing) {
        double delay = (1.0 - nearDock) * maxDelay;                             // near slices move first
        return MacSmooth((MacClamp01(t) - delay) / (1.0 - maxDelay));
    }
    double delay = nearDock * maxDelay;                                         // near slices stay sucked longest
    return 1.0 - MacSmooth((MacClamp01(t) - delay) / (1.0 - maxDelay));
}
static MacQuad MacGenieSliceQuad(double t, int k, int n, const RECT& src, const RECT& dst, bool minimizing) {
    if (n < 1) n = 1;
    bool dockBelow = (dst.top + dst.bottom) / 2 >= (src.top + src.bottom) / 2;
    double e = MacGenieSliceEase(t, k, n, minimizing, dockBelow);
    int srcH = src.bottom - src.top, dstH = dst.bottom - dst.top;
    int sTop = src.top + srcH * k / n, sBtm = src.top + srcH * (k + 1) / n;
    int dTop = dst.top + dstH * k / n, dBtm = dst.top + dstH * (k + 1) / n;
    int bow = (int)(sin(3.14159265358979 * e) * ((dst.left + dst.right) / 2 - (src.left + src.right) / 2) * 0.12);
    MacQuad q;
    q.p[0] = { MacLerpI(src.left,  dst.left,  e) + bow, MacLerpI(sTop, dTop, e) };
    q.p[1] = { MacLerpI(src.right, dst.right, e) + bow, MacLerpI(sTop, dTop, e) };
    q.p[2] = { MacLerpI(src.right, dst.right, e) + bow, MacLerpI(sBtm, dBtm, e) };
    q.p[3] = { MacLerpI(src.left,  dst.left,  e) + bow, MacLerpI(sBtm, dBtm, e) };
    return q;
}
// Overlay alpha: full until the last stretch, then fade into the dock
// (minimize) / fade in out of it (restore). Never fully transparent early.
static int MacGenieAlpha(double t, bool minimizing) {
    double f = minimizing ? MacSmooth((MacClamp01(t) - 0.65) / 0.35)
                          : MacSmooth((0.35 - MacClamp01(t)) / 0.35);
    int a = 255 - (int)(215.0 * f);
    return a < 40 ? 40 : (a > 255 ? 255 : a);
}

// Spotlight pill layout (pure): centred, upper third, width clamped to the
// screen; the window grows downward by one row per result (cap applied by
// the caller). Returns the window rect; row i is pillH + i*rowH inside it.
struct MacSpotGeom { RECT win; int pillH, rowH; };
static MacSpotGeom MacSpotLayout(int scrW, int scrH, int rows, int scalePct) {
    int w = 680 * scalePct / 100;
    if (w > scrW - 32) w = scrW - 32;
    if (w < 280) w = scrW < 312 ? scrW : 280;
    int pillH = 64 * scalePct / 100, rowH = 44 * scalePct / 100;
    if (rows < 0) rows = 0;
    int pad = rows ? 10 * scalePct / 100 : 0;
    int h = pillH + rows * rowH + pad;
    if (rows > 0 && h > scrH - 32) {                                        // small screen / big scaling: squeeze rows
        rowH = (scrH - 32 - pillH - pad) / rows;
        if (rowH < 24) rowH = 24;
        h = pillH + rows * rowH + pad;
    }
    int x = (scrW - w) / 2;
    int y = scrH / 5;                                                       // launcher uses g_scrH/5 too
    if (y + h > scrH - 16) y = scrH - 16 - h > 0 ? scrH - 16 - h : 0;
    MacSpotGeom g; g.win = { x, y, x + w, y + h }; g.pillH = pillH; g.rowH = rowH;
    return g;
}

// ---- foreground app -------------------------------------------------------
static void MacSpotlightShow(const std::wstring& prefill = L"");
static bool MacSpotlightToggle();
static bool MacMinimizeWindow(HWND w);
static bool MacRestoreWindow(HWND w);

// The window the menu bar is "about": the foreground task window, or
// nullptr when StarDesktop itself (bar/desktop/menu/spotlight) is in front.
static HWND MacForegroundApp() {
    HWND fg = GetForegroundWindow();
    if (!fg || fg == g_taskbar || fg == g_desktop || fg == g_menuWnd) return nullptr;
    wchar_t cls[64] = {};
    GetClassNameW(fg, cls, 64);
    if (wcsncmp(cls, L"StarDesktop", 11) == 0) return nullptr;             // our own surfaces
    return fg;
}
// macOS shows the app name, not the window title: exe base name, tidied.
static std::wstring MacForegroundAppName() {
    HWND fg = MacForegroundApp();
    if (!fg) return L"StarDesktop";
    std::wstring exe = StripExt(FileNameOf(ExeOfWindow(fg)));
    if (!exe.empty()) return exe;
    wchar_t t[128] = {};
    if (GetWindowTextW(fg, t, 128) && t[0]) return t;
    return L"App";
}
static std::wstring MacWindowTitle(HWND w) {
    wchar_t t[256] = {};
    if (w && GetWindowTextW(w, t, 256) && t[0]) return t;
    return MacForegroundAppName();
}

// ---- label rects: measure the painted string, cache per bar/font ----------
static void MacMenuLabelRects(HWND bar, RECT out[MAC_M_N]) {
    static int s_widths[5] = { 30, 34, 42, 60, 36 };                        // 10pt fallback if measuring fails
    static int s_gap = 18;
    static std::wstring s_font;
    static int s_barH = -1;
    RECT cr = {};
    if (bar) GetClientRect(bar, &cr);
    int h = cr.bottom > 0 ? cr.bottom : 28;
    if (bar && (s_font != g_themeFont || s_barH != h)) {
        HDC dc = GetDC(bar);
        if (dc) {
            Graphics g(dc);
            FontFamily ff(g_themeFont.empty() ? L"Segoe UI" : g_themeFont.c_str());
            FontFamily fb(L"Segoe UI");
            const FontFamily* use = ff.GetLastStatus() == Ok ? &ff : &fb;
            Font f(use, 10.f, FontStyleRegular, UnitPoint);                 // same size BarRender paints
            StringFormat sf;
            sf.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
            auto measure = [&](const wchar_t* s) {
                RectF bb;
                g.MeasureString(s, -1, &f, RectF(0, 0, 1000, 40), &sf, &bb, nullptr, nullptr);
                return (int)(bb.Width + 0.5f);
            };
            for (int i = 0; i < 5; ++i) { int w = measure(MacMenuLabel(MAC_M_FILE + i)); if (w > 4) s_widths[i] = w; }
            int gap = measure(L"    ");                                     // the painted 4-space separator
            if (gap > 4) s_gap = gap;
            ReleaseDC(bar, dc);
            s_font = g_themeFont; s_barH = h;
        }
    }
    MacMenuRectsFromWidths(g_startRect.left, h, s_widths, s_gap, out);
}

// ---- menu commands --------------------------------------------------------
// IDs are private to this header (TrackPopupMenu TPM_RETURNCMD, dispatched
// here, never sent to BarProc as WM_COMMAND).
enum {
    MAC_ID_ABOUT_SD = 48100, MAC_ID_SETTINGS, MAC_ID_SPOTLIGHT, MAC_ID_LAUNCHER, MAC_ID_STARTMENU,
    MAC_ID_LOCK, MAC_ID_SLEEP, MAC_ID_LOGOUT, MAC_ID_RESTART, MAC_ID_SHUTDOWN,
    MAC_ID_THEME0 = 48120,                                                  // + theme id (ThemeCount() <= 16)
    MAC_ID_APP_ABOUT = 48140, MAC_ID_APP_SETTINGS, MAC_ID_HIDE, MAC_ID_HIDE_OTHERS, MAC_ID_SHOW_ALL, MAC_ID_QUIT,
    MAC_ID_FILE_FM, MAC_ID_FILE_NEWFOLDER, MAC_ID_FILE_NEWTEXT, MAC_ID_FILE_TERMINAL,
    MAC_ID_FILE_SEARCH, MAC_ID_FILE_ULTRA, MAC_ID_FILE_CLOSE,
    MAC_ID_EDIT_UNDO, MAC_ID_EDIT_REDO, MAC_ID_EDIT_CUT, MAC_ID_EDIT_COPY, MAC_ID_EDIT_PASTE,
    MAC_ID_EDIT_ALL, MAC_ID_EDIT_FIND,
    MAC_ID_VIEW_DARK, MAC_ID_VIEW_DOCK, MAC_ID_VIEW_MAG, MAC_ID_VIEW_ICONS,
    MAC_ID_VIEW_MISSION, MAC_ID_VIEW_LAUNCHPAD, MAC_ID_VIEW_DESKTOP, MAC_ID_VIEW_GENIE, MAC_ID_VIEW_SPOT,
    MAC_ID_WIN_MIN, MAC_ID_WIN_ZOOM, MAC_ID_WIN_CLOSE, MAC_ID_WIN_FRONT, MAC_ID_WIN_MINALL, MAC_ID_WIN_RESTOREALL,
    MAC_ID_HELP_ABOUT, MAC_ID_HELP_KEYS, MAC_ID_HELP_FLICKER, MAC_ID_HELP_SETTINGS_TEST,
    MAC_ID_WINLIST0 = 48200                                                 // + index into g_macWinList (cap 40)
};
static std::vector<HWND> g_macWinList;
static HWND g_macEditTarget = nullptr;
static WORD g_macEditKey = 0;

// Edit menu delivery: the popup stole focus, so restore the app first, then
// send the real Ctrl+key. Posted to the bar (WM_APP_MACEDIT) so it runs
// after TrackPopupMenu has fully unwound. Best-effort by nature.
static void MacEditFlush() {
    HWND t = g_macEditTarget; WORD key = g_macEditKey;
    g_macEditTarget = nullptr; g_macEditKey = 0;
    if (!t || !key || !IsWindow(t)) return;
    if (IsIconic(t)) ShowWindow(t, SW_RESTORE);
    ForceForeground(t);
    if (GetForegroundWindow() != t) { Sleep(50); ForceForeground(t); }
    INPUT in[4] = {};
    in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = VK_CONTROL;
    in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = key;
    in[2].type = INPUT_KEYBOARD; in[2].ki.wVk = key; in[2].ki.dwFlags = KEYEVENTF_KEYUP;
    in[3].type = INPUT_KEYBOARD; in[3].ki.wVk = VK_CONTROL; in[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, in, sizeof(INPUT));
}
static void MacSendEditKey(HWND bar, HWND fg, WORD key) {
    if (!fg) return;
    g_macEditTarget = fg; g_macEditKey = key;
    if (bar && PostMessageW(bar, WM_APP_MACEDIT, 0, 0)) return;
    MacEditFlush();                                                         // no bar to post to: do it inline
}

static BOOL CALLBACK MacEnumWinProc(HWND h, LPARAM) {
    if (IsTaskWindow(h) && (int)g_macWinList.size() < 40) g_macWinList.push_back(h);
    return TRUE;
}
static void MacCollectWindows() { g_macWinList.clear(); EnumWindows(MacEnumWinProc, 0); }

static void MacNewFolderOnDesktop() {
    wchar_t desk[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desk))) return;
    std::wstring base = std::wstring(desk) + L"\\New Folder";
    std::wstring path = base;
    for (int i = 2; GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES && i < 100; ++i)
        path = base + L" " + std::to_wstring(i);
    if (CreateDirectoryW(path.c_str(), nullptr)) {
        TipShow(L"New folder", path, 0, false, nullptr, 0, nullptr);
        LaunchFileManager(desk);
    } else {
        TipShow(L"New folder failed", path, 0, false, nullptr, 0, nullptr);
    }
}
static void MacAboutApp(HWND fg) {
    if (!fg) { ShowAbout(); return; }
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    std::wstring exe = ExeOfWindow(fg);
    std::wstring msg = MacForegroundAppName() + L"\n\nWindow: " + MacWindowTitle(fg) +
                       L"\nProgram: " + (exe.empty() ? std::wstring(L"(unknown)") : exe) +
                       L"\nProcess ID: " + std::to_wstring(pid) +
                       L"\n\nStarDesktop can show this much about another app; "
                         L"its own About box, if it has one, lives inside the app.";
    MessageBoxW(nullptr, msg.c_str(), (L"About " + MacForegroundAppName()).c_str(),
                MB_OK | MB_ICONINFORMATION | MB_TOPMOST);
}
static void MacHideOthers(HWND fg) {
    MacCollectWindows();
    for (HWND w : g_macWinList)
        if (w != fg && !IsIconic(w)) MacMinimizeWindow(w);
}
static void MacShowAll() {
    MacCollectWindows();
    for (HWND w : g_macWinList)
        if (IsIconic(w)) ShowWindowAsync(w, SW_RESTORE);                    // bulk: no per-window Genie storm
}
static void MacBringAllToFront(HWND fg) {
    MacCollectWindows();
    for (HWND w : g_macWinList) {
        if (IsIconic(w)) ShowWindowAsync(w, SW_RESTORE);
        BringWindowToTop(w);
    }
    if (fg && IsWindow(fg)) ForceForeground(fg);
}

static void MacMenuCommand(HWND bar, int id, HWND fg) {
    if (id >= MAC_ID_THEME0 && id < MAC_ID_THEME0 + 16) {
        int t = id - MAC_ID_THEME0;
        if (t < ThemeCount()) ThemeApply(t);
        return;
    }
    if (id >= MAC_ID_WINLIST0 && id < MAC_ID_WINLIST0 + 40) {
        int i = id - MAC_ID_WINLIST0;
        if (i < (int)g_macWinList.size() && IsWindow(g_macWinList[i])) MacRestoreWindow(g_macWinList[i]);
        return;
    }
    switch (id) {
    case MAC_ID_ABOUT_SD: case MAC_ID_HELP_ABOUT: ShowAbout(); break;
    case MAC_ID_SETTINGS: ShowSettings(); break;
    case MAC_ID_SPOTLIGHT: case MAC_ID_FILE_SEARCH: MacSpotlightShow(); break;
    case MAC_ID_LAUNCHER: ToggleLauncher(); break;
    case MAC_ID_STARTMENU: ToggleMenu(); break;
    case MAC_ID_LOCK: DoPower(0); break;
    case MAC_ID_SLEEP:                                                      // same route as the :sleep command
        ShellExecuteW(nullptr, L"open", L"rundll32.exe", L"powrprof.dll,SetSuspendState 0,1,0", nullptr, SW_HIDE);
        break;
    case MAC_ID_LOGOUT:
        if (MessageBoxW(nullptr, L"Log out of Windows? Unsaved work in open apps may be lost.",
                        L"StarDesktop", MB_YESNO | MB_ICONQUESTION | MB_TOPMOST) == IDYES)
            DoPower(1);
        break;
    case MAC_ID_RESTART: DoPower(2); break;                                 // DoPower confirms restart/shutdown itself
    case MAC_ID_SHUTDOWN: DoPower(3); break;
    case MAC_ID_APP_ABOUT: MacAboutApp(fg); break;
    case MAC_ID_HIDE: if (fg) MacMinimizeWindow(fg); break;
    case MAC_ID_HIDE_OTHERS: MacHideOthers(fg); break;
    case MAC_ID_SHOW_ALL: MacShowAll(); break;
    case MAC_ID_QUIT: if (fg) PostMessageW(fg, WM_CLOSE, 0, 0); break;     // app may prompt/refuse - that is its right
    case MAC_ID_FILE_FM: LaunchFileManager(L""); break;
    case MAC_ID_FILE_NEWFOLDER: MacNewFolderOnDesktop(); break;
    case MAC_ID_FILE_NEWTEXT: NewTextDocument(); break;
    case MAC_ID_FILE_TERMINAL: OpenTerminal(); break;
    case MAC_ID_FILE_ULTRA: OpenUltraSearch(); break;
    case MAC_ID_FILE_CLOSE: case MAC_ID_WIN_CLOSE:
        if (fg) PostMessageW(fg, WM_CLOSE, 0, 0);
        break;
    case MAC_ID_EDIT_UNDO: MacSendEditKey(bar, fg, 'Z'); break;
    case MAC_ID_EDIT_REDO: MacSendEditKey(bar, fg, 'Y'); break;
    case MAC_ID_EDIT_CUT: MacSendEditKey(bar, fg, 'X'); break;
    case MAC_ID_EDIT_COPY: MacSendEditKey(bar, fg, 'C'); break;
    case MAC_ID_EDIT_PASTE: MacSendEditKey(bar, fg, 'V'); break;
    case MAC_ID_EDIT_ALL: MacSendEditKey(bar, fg, 'A'); break;
    case MAC_ID_EDIT_FIND: MacSendEditKey(bar, fg, 'F'); break;
    case MAC_ID_VIEW_DARK: {
        int t = ThemeIdByKey(MacIsDark() ? L"macos-light" : L"macos-dark");
        if (t >= 0) ThemeApply(t);
        break; }
    case MAC_ID_VIEW_DOCK: ToggleDock(); break;
    case MAC_ID_VIEW_MAG: DockSetMag(!DockGetMag()); break;
    case MAC_ID_VIEW_ICONS: DeskToggleHideIcons(true); break;
    case MAC_ID_VIEW_MISSION: ToggleMission(); break;
    case MAC_ID_VIEW_LAUNCHPAD: ToggleLaunchpad(); break;
    case MAC_ID_VIEW_DESKTOP: ToggleDesktop(); break;
    case MAC_ID_VIEW_GENIE: RegSetDword(L"MacGenie", MacGenieEnabled() ? 0 : 1); break;
    case MAC_ID_VIEW_SPOT: RegSetDword(L"MacSpotlightPill", MacSpotlightEnabled() ? 0 : 1); break;
    case MAC_ID_WIN_MIN: if (fg) MacMinimizeWindow(fg); break;
    case MAC_ID_WIN_ZOOM:
        if (fg) ShowWindow(fg, IsZoomed(fg) ? SW_RESTORE : SW_MAXIMIZE);
        break;
    case MAC_ID_WIN_FRONT: MacBringAllToFront(fg); break;
    case MAC_ID_WIN_MINALL: MinimizeAll(); break;
    case MAC_ID_WIN_RESTOREALL: RestoreAll(); break;
    case MAC_ID_HELP_KEYS: ShowShortcutGuide(); break;
    case MAC_ID_HELP_FLICKER: MacSpotlightShow(L":flicker"); break;         // prefilled; Enter runs it (real command path)
    case MAC_ID_HELP_SETTINGS_TEST: MacSpotlightShow(L":settingstest"); break;
    }
}

// Build one menu-bar popup. Every item does something real; the single
// greyed item (app Settings) says why in its label.
static HMENU MacBuildMenu(int which, HWND fg) {
    HMENU m = CreatePopupMenu();
    if (!m) return nullptr;
    std::wstring app = MacForegroundAppName();
    auto add = [&](UINT flags, UINT_PTR id, const std::wstring& s) { AppendMenuW(m, MF_STRING | flags, id, s.c_str()); };
    auto sep = [&]() { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); };
    UINT noApp = fg ? 0 : (MF_GRAYED | MF_DISABLED);
    switch (which) {
    case MAC_M_STAR: {
        add(0, MAC_ID_ABOUT_SD, L"About StarDesktop");
        sep();
        add(0, MAC_ID_SETTINGS, L"Settings...");
        HMENU themes = CreatePopupMenu();
        for (int i = 0; i < ThemeCount() && i < 16; ++i)
            AppendMenuW(themes, MF_STRING | (g_themeId == i ? MF_CHECKED : 0),
                        (UINT_PTR)(MAC_ID_THEME0 + i), ThemeName(i));
        AppendMenuW(m, MF_POPUP, (UINT_PTR)themes, L"Era Theme");
        sep();
        add(0, MAC_ID_SPOTLIGHT, L"Search (Spotlight)...");
        add(0, MAC_ID_STARTMENU, L"Start Menu");
        add(0, MAC_ID_LAUNCHER, L"Launcher (Alt+Space)");
        sep();
        add(0, MAC_ID_LOCK, L"Lock Screen");
        add(0, MAC_ID_SLEEP, L"Sleep");
        add(0, MAC_ID_LOGOUT, L"Log Out...");
        add(0, MAC_ID_RESTART, L"Restart...");
        add(0, MAC_ID_SHUTDOWN, L"Shut Down...");
        break; }
    case MAC_M_APP:
        add(0, MAC_ID_APP_ABOUT, L"About " + app);
        sep();
        // Greyed on purpose: Windows gives a shell no way to open another
        // app's settings; pretending otherwise would be a dead menu item.
        add(MF_GRAYED | MF_DISABLED, MAC_ID_APP_SETTINGS, L"Settings... (inside the app)");
        sep();
        add(noApp, MAC_ID_HIDE, L"Hide " + app + L" (minimize)");
        add(0, MAC_ID_HIDE_OTHERS, L"Hide Others (minimize)");
        add(0, MAC_ID_SHOW_ALL, L"Show All");
        sep();
        add(noApp, MAC_ID_QUIT, L"Quit " + app + L" (close window)");
        break;
    case MAC_M_FILE:
        add(0, MAC_ID_FILE_FM, L"New File Manager Window");
        add(0, MAC_ID_FILE_NEWFOLDER, L"New Folder on Desktop");
        add(0, MAC_ID_FILE_NEWTEXT, L"New Text Document");
        add(0, MAC_ID_FILE_TERMINAL, L"Open Terminal");
        sep();
        add(0, MAC_ID_FILE_SEARCH, L"Search (Spotlight)...");
        add(0, MAC_ID_FILE_ULTRA, L"UltraSearch (all drives)...");
        sep();
        add(noApp, MAC_ID_FILE_CLOSE, L"Close Window");
        add(0, MAC_ID_SETTINGS, L"StarDesktop Settings...");
        break;
    case MAC_M_EDIT:
        // Real keys, sent to the foreground app after focus is restored.
        // Whether the app honours them is up to the app (best-effort).
        add(noApp, MAC_ID_EDIT_UNDO, L"Undo\tCtrl+Z");
        add(noApp, MAC_ID_EDIT_REDO, L"Redo\tCtrl+Y");
        sep();
        add(noApp, MAC_ID_EDIT_CUT, L"Cut\tCtrl+X");
        add(noApp, MAC_ID_EDIT_COPY, L"Copy\tCtrl+C");
        add(noApp, MAC_ID_EDIT_PASTE, L"Paste\tCtrl+V");
        sep();
        add(noApp, MAC_ID_EDIT_ALL, L"Select All\tCtrl+A");
        add(noApp, MAC_ID_EDIT_FIND, L"Find...\tCtrl+F");
        break;
    case MAC_M_VIEW:
        add(MacIsDark() ? MF_CHECKED : 0, MAC_ID_VIEW_DARK, L"Dark Mode");
        sep();
        add(DockAnyOnFwd() ? MF_CHECKED : 0, MAC_ID_VIEW_DOCK, L"Show Dock");
        add(DockGetMag() ? MF_CHECKED : 0, MAC_ID_VIEW_MAG, L"Dock Magnification");
        add(!g_deskHideIcons ? MF_CHECKED : 0, MAC_ID_VIEW_ICONS, L"Desktop Icons");
        sep();
        add(0, MAC_ID_VIEW_MISSION, L"Mission Control");
        add(0, MAC_ID_VIEW_LAUNCHPAD, L"Launchpad");
        add(0, MAC_ID_VIEW_DESKTOP, L"Show Desktop");
        sep();
        add(MacGenieEnabled() ? MF_CHECKED : 0, MAC_ID_VIEW_GENIE, L"Genie Minimize");
        add(MacSpotlightEnabled() ? MF_CHECKED : 0, MAC_ID_VIEW_SPOT, L"Spotlight Search Pill");
        break;
    case MAC_M_WINDOW: {
        add(noApp, MAC_ID_WIN_MIN, L"Minimize");
        add(noApp, MAC_ID_WIN_ZOOM, L"Zoom (maximize / restore)");
        add(noApp, MAC_ID_WIN_CLOSE, L"Close");
        sep();
        add(0, MAC_ID_WIN_FRONT, L"Bring All to Front");
        add(0, MAC_ID_WIN_MINALL, L"Minimize All");
        add(0, MAC_ID_WIN_RESTOREALL, L"Restore Minimized (Show Desktop undo)");
        MacCollectWindows();
        if (!g_macWinList.empty()) {
            sep();
            for (size_t i = 0; i < g_macWinList.size(); ++i) {
                HWND w = g_macWinList[i];
                std::wstring t = MacWindowTitle(w);
                if (t.size() > 64) t = t.substr(0, 61) + L"...";
                if (IsIconic(w)) t += L" (minimized)";
                add(w == fg ? MF_CHECKED : 0, (UINT_PTR)(MAC_ID_WINLIST0 + (int)i), t);
            }
        }
        break; }
    case MAC_M_HELP:
        add(0, MAC_ID_HELP_ABOUT, L"About StarDesktop");
        add(0, MAC_ID_HELP_KEYS, L"Keyboard Shortcuts");
        sep();
        add(0, MAC_ID_HELP_FLICKER, L"Spotlight: :flicker (repaint diagnostic)...");
        add(0, MAC_ID_HELP_SETTINGS_TEST, L"Spotlight: :settingstest...");
        break;
    }
    return m;
}

// BarProc entry point (see integration note 2). Client coords on the bar.
// True = handled (a menu opened, even if dismissed); false = not ours,
// caller continues with its normal click handling.
static bool MacBarClick(HWND bar, int x, int y) {
    if (!bar || !MacMenuBarEnabled()) return false;
    RECT rects[MAC_M_N];
    MacMenuLabelRects(bar, rects);
    int which = MacMenuHit(rects, x, y);
    if (which < 0) return false;
    HWND fg = MacForegroundApp();                                           // capture BEFORE the popup takes focus
    HMENU m = MacBuildMenu(which, fg);
    if (!m) return false;
    POINT pt = { rects[which].left, rects[which].bottom };
    ClientToScreen(bar, &pt);
    SetForegroundWindow(bar);                                               // TrackPopupMenu owner-focus rule
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_LEFTBUTTON,
                             pt.x, pt.y, 0, bar, nullptr);
    PostMessageW(bar, WM_NULL, 0, 0);                                       // documented popup-menu tidy-up
    DestroyMenu(m);
    if (cmd) MacMenuCommand(bar, cmd, fg);
    else if (fg && IsWindow(fg) && GetForegroundWindow() == bar)
        ForceForeground(fg);                                                // dismissed: hand focus back
    return true;
}

// ---- Genie minimize / restore ---------------------------------------------
// One layered overlay window, one timer, ~60 fps, present only when the
// frame time actually advanced (4.78.1 present-skip friendly: no repaint
// storm, nothing invalidates the bar/desktop). The minimize itself is never
// delayed: snapshot -> start overlay -> ShowWindow(SW_MINIMIZE) at once.
#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif
static const wchar_t* CLS_MACGENIE = L"StarDesktopMacGenie";
static const int MAC_GENIE_SLICES = 28;
struct MacSnapCache { HBITMAP bmp; int w, h; RECT rect; ULONGLONG tick; };
static std::map<HWND, MacSnapCache> g_macSnapCache;                         // for reverse Genie on restore
struct MacGenieAnim {
    HWND wnd = nullptr, target = nullptr;
    bool active = false, minimizing = true;
    RECT src = {}, dst = {}, uni = {};
    ULONGLONG t0 = 0; int ms = 350;
    HBITMAP snap = nullptr; int snapW = 0, snapH = 0;                       // owned
    Bitmap* snapBmp = nullptr;                                              // owned GDI+ view of snap
    HDC dibDC = nullptr; HBITMAP dib = nullptr; void* dibBits = nullptr;    // owned frame buffer
    int dibW = 0, dibH = 0;
    double lastT = -1;
};
static MacGenieAnim g_macGenie;
static HWINEVENTHOOK g_macGenieHook = nullptr;
static HWND g_macGenieSuppress = nullptr;                                   // own minimize: WinEvent hook ignores it
static ULONGLONG g_macGenieSuppressAt = 0;

static HBITMAP MacMakeDib(int w, int h, void** bits) {
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;                   // top-down
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    return CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, bits, nullptr, 0);
}
// Snapshot a window into a 32bpp DIB with alpha forced opaque. PrintWindow
// first (occlusion-proof), screen BitBlt fallback (may catch occluders -
// labelled in the header). Blank/black results (elevated, DRM, already
// iconic) are rejected so the caller falls back to a plain minimize.
static HBITMAP MacSnapshotWindow(HWND w, const RECT& wr, int* outW, int* outH) {
    if (!w || !IsWindow(w) || IsHungAppWindow(w)) return nullptr;
    int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    if (ww < 80 || wh < 60 || ww > 8192 || wh > 8192) return nullptr;
    void* bits = nullptr;
    HBITMAP dib = MacMakeDib(ww, wh, &bits);
    if (!dib || !bits) { if (dib) DeleteObject(dib); return nullptr; }
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) { DeleteObject(dib); return nullptr; }
    HGDIOBJ old = SelectObject(dc, dib);
    bool ok = PrintWindow(w, dc, PW_RENDERFULLCONTENT) != FALSE;
    if (!ok) {
        HDC scr = GetDC(nullptr);
        ok = scr && BitBlt(dc, 0, 0, ww, wh, scr, wr.left, wr.top, SRCCOPY) != FALSE;
        if (scr) ReleaseDC(nullptr, scr);
    }
    SelectObject(dc, old);
    DeleteDC(dc);
    if (!ok) { DeleteObject(dib); return nullptr; }
    BYTE* px = (BYTE*)bits;
    long long lit = 0, sampled = 0;
    for (int y = 0; y < wh; y += 7)
        for (int x = 0; x < ww; x += 7) {
            BYTE* p = px + ((size_t)y * ww + x) * 4;
            if (p[0] > 8 || p[1] > 8 || p[2] > 8) ++lit;
            ++sampled;
        }
    if (sampled == 0 || lit * 50 < sampled) { DeleteObject(dib); return nullptr; }   // >98% black: not a real snapshot
    for (size_t i = 3; i < (size_t)ww * wh * 4; i += 4) px[i] = 255;        // PrintWindow alpha is unreliable
    *outW = ww; *outH = wh;
    return dib;
}
static void MacSnapCacheStore(HWND w, HBITMAP snap, int sw, int sh, const RECT& rect) {
    // Downscaled copy for the reverse animation (cap memory: 8 windows).
    int cw = sw, ch = sh;
    if (cw > 1024) { ch = ch * 1024 / cw; cw = 1024; }
    if (ch > 1024) { cw = cw * 1024 / ch; ch = 1024; }
    if (cw < 8 || ch < 8) return;
    void* bits = nullptr;
    HBITMAP copy = MacMakeDib(cw, ch, &bits);
    if (!copy) return;
    HDC sdc = CreateCompatibleDC(nullptr), ddc = CreateCompatibleDC(nullptr);
    if (!sdc || !ddc) {
        if (sdc) DeleteDC(sdc);
        if (ddc) DeleteDC(ddc);
        DeleteObject(copy);
        return;
    }
    HGDIOBJ so = SelectObject(sdc, snap), do_ = SelectObject(ddc, copy);
    SetStretchBltMode(ddc, HALFTONE);
    StretchBlt(ddc, 0, 0, cw, ch, sdc, 0, 0, sw, sh, SRCCOPY);
    SelectObject(sdc, so); SelectObject(ddc, do_);
    DeleteDC(sdc); DeleteDC(ddc);
    auto it = g_macSnapCache.find(w);
    if (it != g_macSnapCache.end()) { DeleteObject(it->second.bmp); g_macSnapCache.erase(it); }
    while (g_macSnapCache.size() >= 8) {
        auto oldest = g_macSnapCache.begin();
        for (auto i = g_macSnapCache.begin(); i != g_macSnapCache.end(); ++i)
            if (i->second.tick < oldest->second.tick) oldest = i;
        DeleteObject(oldest->second.bmp);
        g_macSnapCache.erase(oldest);
    }
    MacSnapCache c = { copy, cw, ch, rect, GetTickCount64() };
    g_macSnapCache[w] = c;
}
static RECT MacGenieTargetRect(HWND w, const RECT& wr) {
    RECT r = {};
    if (MacDockIconRectFor(w, &r) && r.right > r.left && r.bottom > r.top) return r;
    HWND dock = FindWindowW(L"StarDesktopDock", nullptr);                   // no icon for this app: dock centre
    if (dock && IsWindowVisible(dock) && GetWindowRect(dock, &r) && r.right > r.left) {
        int cx = (r.left + r.right) / 2;
        return { cx - 24, r.top, cx + 24, r.bottom };
    }
    RECT wa = MonWork(MonAtRect(wr));                                       // last resort: bottom-centre of the work area
    int cx = (wa.left + wa.right) / 2;
    return { cx - 40, wa.bottom - 40, cx + 40, wa.bottom };
}
static void MacGenieFreeFrame() {
    if (g_macGenie.snapBmp) { delete g_macGenie.snapBmp; g_macGenie.snapBmp = nullptr; }
    if (g_macGenie.snap) { DeleteObject(g_macGenie.snap); g_macGenie.snap = nullptr; }
    if (g_macGenie.dibDC) { DeleteDC(g_macGenie.dibDC); g_macGenie.dibDC = nullptr; }
    if (g_macGenie.dib) { DeleteObject(g_macGenie.dib); g_macGenie.dib = nullptr; }
    g_macGenie.dibBits = nullptr; g_macGenie.dibW = g_macGenie.dibH = 0;
}
static void MacGenieFinish(bool completeRestore) {
    if (g_macGenie.wnd) { KillTimer(g_macGenie.wnd, 1); ShowWindow(g_macGenie.wnd, SW_HIDE); }
    HWND target = g_macGenie.target;
    bool wasRestore = g_macGenie.active && !g_macGenie.minimizing;
    g_macGenie.active = false; g_macGenie.target = nullptr; g_macGenie.lastT = -1;
    MacGenieFreeFrame();
    if (completeRestore && wasRestore && target && IsWindow(target)) ActivateWindow(target);
}
static void MacGenieRender(double t) {
    MacGenieAnim& a = g_macGenie;
    if (!a.active || !a.wnd || !a.snapBmp || !a.dibBits) return;
    if (t == a.lastT) return;                                               // present-skip: same frame, no ULW
    a.lastT = t;
    memset(a.dibBits, 0, (size_t)a.dibW * a.dibH * 4);
    {
        Bitmap frame(a.dibW, a.dibH, a.dibW * 4, PixelFormat32bppPARGB, (BYTE*)a.dibBits);
        Graphics g(&frame);
        g.SetInterpolationMode(InterpolationModeBilinear);
        g.SetCompositingMode(CompositingModeSourceOver);
        ColorMatrix cm = {};
        cm.m[0][0] = cm.m[1][1] = cm.m[2][2] = 1.0f;
        cm.m[3][3] = MacGenieAlpha(t, a.minimizing) / 255.0f;
        cm.m[4][4] = 1.0f;
        ImageAttributes ia;
        ia.SetColorMatrix(&cm, ColorMatrixFlagsDefault, ColorAdjustTypeBitmap);
        int ox = a.uni.left, oy = a.uni.top;
        for (int k = 0; k < MAC_GENIE_SLICES; ++k) {
            MacQuad q = MacGenieSliceQuad(t, k, MAC_GENIE_SLICES, a.src, a.dst, a.minimizing);
            Point dest[3] = { { q.p[0].x - ox, q.p[0].y - oy },
                              { q.p[1].x - ox, q.p[1].y - oy },
                              { q.p[3].x - ox, q.p[3].y - oy } };          // TL, TR, BL = parallelogram
            int sy = a.snapH * k / MAC_GENIE_SLICES;
            int sh = a.snapH * (k + 1) / MAC_GENIE_SLICES - sy;
            if (sh < 1) sh = 1;
            if (sy + sh > a.snapH) sh = a.snapH - sy;
            g.DrawImage(a.snapBmp, dest, 3, 0, sy, a.snapW, sh, UnitPixel, &ia);
        }
    }
    POINT pos = { a.uni.left, a.uni.top }, srcPt = { 0, 0 };
    SIZE sz = { a.dibW, a.dibH };
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    HDC scr = GetDC(nullptr);
    // DIB stays selected in dibDC during ULW (see 4.71.0 lesson in main.cpp).
    UpdateLayeredWindow(a.wnd, scr, &pos, &sz, a.dibDC, &srcPt, 0, &bf, ULW_ALPHA);
    ReleaseDC(nullptr, scr);
}
static LRESULT CALLBACK MacGenieProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_TIMER && w == 1) {
        if (!g_macGenie.active) { KillTimer(h, 1); return 0; }
        double t = (double)(GetTickCount64() - g_macGenie.t0) / (double)g_macGenie.ms;
        if (t >= 1.0) { MacGenieRender(1.0); MacGenieFinish(true); return 0; }
        MacGenieRender(t);
        return 0;
    }
    if (m == WM_NCHITTEST) return HTTRANSPARENT;
    return DefWindowProcW(h, m, w, l);
}
// Takes ownership of snap. src = window rect, dst = dock icon rect.
static bool MacGenieStart(HWND target, bool minimizing, HBITMAP snap, int sw, int sh,
                          const RECT& src, const RECT& dst) {
    if (!snap) return false;
    if (g_macGenie.active) MacGenieFinish(true);                            // one animation at a time; finish, never stack
    RECT uni = { imin(src.left, dst.left) - 8, imin(src.top, dst.top) - 8,
                 imax(src.right, dst.right) + 8, imax(src.bottom, dst.bottom) + 8 };
    int uw = uni.right - uni.left, uh = uni.bottom - uni.top;
    if (uw < 16 || uh < 16 || uw > 16384 || uh > 16384) { DeleteObject(snap); return false; }
    if (!g_macGenie.wnd) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc); wc.lpfnWndProc = MacGenieProc; wc.hInstance = g_inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.lpszClassName = CLS_MACGENIE;
        RegisterClassExW(&wc);
        g_macGenie.wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
                                         CLS_MACGENIE, L"", WS_POPUP, uni.left, uni.top, uw, uh,
                                         nullptr, nullptr, g_inst, nullptr);
        if (!g_macGenie.wnd) { DeleteObject(snap); return false; }
    }
    MacGenieAnim& a = g_macGenie;
    a.target = target; a.minimizing = minimizing; a.src = src; a.dst = dst; a.uni = uni;
    a.ms = MacGenieMs(); a.t0 = GetTickCount64(); a.lastT = -1;
    a.snap = snap; a.snapW = sw; a.snapH = sh;
    a.snapBmp = new Bitmap(snap, nullptr);
    if (!a.snapBmp || a.snapBmp->GetLastStatus() != Ok) { MacGenieFreeFrame(); return false; }
    a.dib = MacMakeDib(uw, uh, &a.dibBits);
    if (!a.dib || !a.dibBits) { MacGenieFreeFrame(); return false; }
    a.dibW = uw; a.dibH = uh;
    a.dibDC = CreateCompatibleDC(nullptr);
    if (!a.dibDC) { MacGenieFreeFrame(); return false; }
    SelectObject(a.dibDC, a.dib);
    a.active = true;
    // 4.82.1: paint frame 0 via ULW_ALPHA BEFORE showing so a reused Genie window never flashes the previous animation
    MacGenieRender(0.0);
    SetWindowPos(a.wnd, HWND_TOPMOST, uni.left, uni.top, uw, uh, SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOREDRAW);
    SetTimer(a.wnd, 1, 16, nullptr);                                        // ~60 fps; render skips unchanged t
    return true;
}
static bool MacGenieWanted() {
    return MacThemeActive() && MacGenieEnabled() && !MacReducedMotion();
}
static bool MacIsFullscreen(HWND w, const RECT& wr) {
    RECT mr = MonRect(MonAtRect(wr));
    return wr.left <= mr.left + 2 && wr.top <= mr.top + 2 &&
           wr.right >= mr.right - 2 && wr.bottom >= mr.bottom - 2 && !IsZoomed(w);
}
// Entry point: use instead of ShowWindow(w, SW_MINIMIZE). Always minimizes;
// animates only when theme/setting/motion/snapshot all allow.
static bool MacMinimizeWindow(HWND w) {
    if (!w || !IsWindow(w)) return false;
    if (IsIconic(w)) return true;
    RECT wr = {};
    if (MacGenieWanted() && GetWindowRect(w, &wr) && !MacIsFullscreen(w, wr)) {
        int sw = 0, sh = 0;
        HBITMAP snap = MacSnapshotWindow(w, wr, &sw, &sh);
        if (snap) {
            MacSnapCacheStore(w, snap, sw, sh, wr);
            RECT dst = MacGenieTargetRect(w, wr);
            if (MacGenieStart(w, true, snap, sw, sh, wr, dst)) {
                g_macGenieSuppress = w; g_macGenieSuppressAt = GetTickCount64();
                ShowWindow(w, SW_MINIMIZE);                                 // immediate; overlay covers the pop
                return true;
            }
        }
    }
    ShowWindow(w, SW_MINIMIZE);
    return true;
}
// Entry point: use instead of ActivateWindow(w) for iconic windows. Reverse
// Genie only from a cached snapshot (an iconic window cannot be snapshotted
// reliably); no cache / stale cache = plain activate, immediately.
static bool MacRestoreWindow(HWND w) {
    if (!w || !IsWindow(w)) return false;
    if (!IsIconic(w) || !MacGenieWanted()) { ActivateWindow(w); return true; }
    auto it = g_macSnapCache.find(w);
    if (it == g_macSnapCache.end() || GetTickCount64() - it->second.tick > 10 * 60 * 1000) {
        ActivateWindow(w);
        return true;
    }
    MacSnapCache c = it->second;
    g_macSnapCache.erase(it);                                               // cache entry is consumed
    RECT dst = MacGenieTargetRect(w, c.rect);
    if (!MacGenieStart(w, false, c.bmp, c.w, c.h, c.rect, dst)) {          // owns c.bmp either way
        ActivateWindow(w);
        return true;
    }
    return true;                                                            // MacGenieFinish activates at t=1
}
// External minimizes (titlebar button, Win+Down): snapshot at
// MINIMIZESTART is racy - the blank check in MacSnapshotWindow is the guard,
// and failure simply means no animation. External restores are NOT hooked:
// MINIMIZEEND fires after the window is already visible, so a reverse
// overlay would double-image; reverse Genie runs via MacRestoreWindow.
static void CALLBACK MacGenieWinEventProc(HWINEVENTHOOK, DWORD ev, HWND hwnd, LONG idObj, LONG idChild, DWORD, DWORD) {
    if (ev != EVENT_SYSTEM_MINIMIZESTART || idObj != OBJID_WINDOW || idChild != CHILDID_SELF) return;
    if (!hwnd || !IsWindow(hwnd) || hwnd == g_taskbar || hwnd == g_desktop) return;
    if (hwnd == g_macGenieSuppress && GetTickCount64() - g_macGenieSuppressAt < 1000) return;
    if (!MacGenieWanted() || IsIconic(hwnd)) return;
    RECT wr = {};
    if (!GetWindowRect(hwnd, &wr) || MacIsFullscreen(hwnd, wr)) return;
    int sw = 0, sh = 0;
    HBITMAP snap = MacSnapshotWindow(hwnd, wr, &sw, &sh);
    if (!snap) return;
    MacSnapCacheStore(hwnd, snap, sw, sh, wr);
    MacGenieStart(hwnd, true, snap, sw, sh, wr, MacGenieTargetRect(hwnd, wr));
}
static void MacGenieInit() {
    if (!g_macGenieHook)
        g_macGenieHook = SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZESTART,
                                         nullptr, MacGenieWinEventProc, 0, 0,
                                         WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
}
static void MacGenieDone() {
    if (g_macGenieHook) { UnhookWinEvent(g_macGenieHook); g_macGenieHook = nullptr; }
    MacGenieFinish(true);
    for (auto& kv : g_macSnapCache) DeleteObject(kv.second.bmp);
    g_macSnapCache.clear();
    if (g_macGenie.wnd) { DestroyWindow(g_macGenie.wnd); g_macGenie.wnd = nullptr; }
}

// ---- Spotlight pill ---------------------------------------------------------
// Presentation only: the query goes into the real launcher engine
// (g_query + UpdateResults), rows are copies of g_results, Enter runs
// ActivateResult - so apps, files (async MFT hits included, via the poll
// timer), ":" commands, "=" math and web rows all behave as in the
// launcher. The start menu is hidden while the pill is up; they never stack.
static const wchar_t* CLS_MACSPOT = L"StarDesktopMacSpotlight";
static const int MAC_SPOT_MAXROWS = 8;
struct MacSpotState {
    HWND wnd = nullptr, edit = nullptr;
    std::vector<Result> rows;                                               // copies; icons owned by the engine
    int sel = 0, hot = -1;
    bool updating = false;                                                  // guard EN_CHANGE during programmatic set
    size_t lastResultCount = 0;
    std::wstring lastStatus;
};
static MacSpotState g_macSpot;
static WNDPROC g_macSpotEditOrig = nullptr;

static int MacSpotScalePct() { return g_dpiY * 100 / 96; }
static int MacSpotDisplayRows() {
    int n = (int)g_macSpot.rows.size();
    if (n == 0 && !Trim(g_query).empty()) return 1;                         // status row ("Searching..." / no match)
    return n;
}
static void MacSpotLayoutWindow() {
    if (!g_macSpot.wnd) return;
    MacSpotGeom g = MacSpotLayout(g_scrW, g_scrH, MacSpotDisplayRows(), MacSpotScalePct());
    int w = g.win.right - g.win.left, h = g.win.bottom - g.win.top;
    RECT cur = {}; GetWindowRect(g_macSpot.wnd, &cur);
    bool moved = cur.left != g.win.left || cur.top != g.win.top ||
                 (cur.right - cur.left) != w || (cur.bottom - cur.top) != h;
    if (moved) {
        SetWindowPos(g_macSpot.wnd, HWND_TOPMOST, g.win.left, g.win.top, w, h, SWP_NOACTIVATE | SWP_NOREDRAW);
        int r = Sc(18);
        HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, r * 2, r * 2);
        if (rgn) SetWindowRgn(g_macSpot.wnd, rgn, FALSE);                   // system owns the region now
        if (g_macSpot.edit) {
            int eh = Sc(32);
            SetWindowPos(g_macSpot.edit, nullptr, Sc(54), (g.pillH - eh) / 2, w - Sc(54) - Sc(18), eh,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    InvalidateRect(g_macSpot.wnd, nullptr, FALSE);
}
static void MacSpotCopyRows(bool keepSel) {
    g_macSpot.rows.clear();
    for (size_t i = 0; i < g_results.size() && (int)g_macSpot.rows.size() < MAC_SPOT_MAXROWS; ++i)
        g_macSpot.rows.push_back(g_results[i]);
    g_macSpot.lastResultCount = g_results.size();
    g_macSpot.lastStatus = g_status;
    if (!keepSel) g_macSpot.sel = 0;
    if (g_macSpot.sel >= (int)g_macSpot.rows.size()) g_macSpot.sel = imax(0, (int)g_macSpot.rows.size() - 1);
    MacSpotLayoutWindow();
}
static void MacSpotRefresh() {
    if (!g_macSpot.edit) return;
    wchar_t buf[512] = {};
    GetWindowTextW(g_macSpot.edit, buf, 512);
    g_launch = true;                                                        // launcher semantics: recents when empty
    g_query = Trim(buf);
    g_resSel = g_resTop = 0;
    UpdateResults();
    MacSpotCopyRows(false);
}
static void MacSpotHide() {
    if (g_macSpot.wnd && IsWindowVisible(g_macSpot.wnd)) {
        KillTimer(g_macSpot.wnd, 1);
        ShowWindow(g_macSpot.wnd, SW_HIDE);
    }
    g_launch = false;                                                       // start menu idle state stays clean
}
static void MacSpotActivate(int mode) {
    if (g_macSpot.rows.empty()) return;
    // Re-sync with the engine (async file hits may have shifted indices);
    // rows are always the head of g_results, so sel is the engine index.
    MacSpotCopyRows(true);
    int idx = g_macSpot.sel;
    if (idx < 0 || idx >= (int)g_results.size()) return;
    MacSpotHide();
    ActivateResult(idx, mode);                                              // real launcher activation (mode 1 = admin)
}
static void MacSpotMoveSel(int d) {
    int n = (int)g_macSpot.rows.size();
    if (!n) return;
    g_macSpot.sel += d;
    if (g_macSpot.sel < 0) g_macSpot.sel = 0;
    if (g_macSpot.sel >= n) g_macSpot.sel = n - 1;
    if (g_macSpot.wnd) InvalidateRect(g_macSpot.wnd, nullptr, FALSE);
}
static LRESULT CALLBACK MacSpotEditProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN) {
        if (w == VK_ESCAPE) { MacSpotHide(); return 0; }
        if (w == VK_RETURN) { MacSpotActivate((GetKeyState(VK_CONTROL) & 0x8000) ? 1 : 0); return 0; }
        if (w == VK_UP) { MacSpotMoveSel(-1); return 0; }
        if (w == VK_DOWN) { MacSpotMoveSel(1); return 0; }
    }
    if (m == WM_CHAR && (w == VK_RETURN || w == VK_ESCAPE)) return 0;       // no beep
    return CallWindowProcW(g_macSpotEditOrig, h, m, w, l);
}
static void MacSpotPaint(HWND h) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT r; GetClientRect(h, &r);
    if (r.right <= 0 || r.bottom <= 0) { EndPaint(h, &ps); return; }
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = mem ? CreateCompatibleBitmap(dc, r.right, r.bottom) : nullptr;
    if (!mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        EndPaint(h, &ps); return;
    }
    HGDIOBJ old = SelectObject(mem, bmp);
    {
        Graphics g(mem);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        FillRectC(g, C_PANEL, 0, 0, r.right, r.bottom);
        Pen bp(ToColor(C_BORDER), 1.f);
        g.DrawRectangle(&bp, 0, 0, r.right - 1, r.bottom - 1);
        MacSpotGeom geom = MacSpotLayout(g_scrW, g_scrH, MacSpotDisplayRows(), MacSpotScalePct());
        DrawTextC(g, L"\uE721", C_MUTED, RectF((REAL)Sc(16), 0, (REAL)Sc(34), (REAL)geom.pillH),
                  15.f, false, StringAlignmentCenter, false, L"Segoe MDL2 Assets");   // magnifier
        int rows = MacSpotDisplayRows();
        if (rows > 0) {
            FillRectC(g, C_BORDER, Sc(16), geom.pillH, r.right - Sc(32), 1);
            for (int i = 0; i < rows; ++i) {
                int y = geom.pillH + Sc(5) + i * geom.rowH;
                if (g_macSpot.rows.empty()) {                               // status row, not selectable
                    std::wstring s = g_status.empty() ? L"No results" : g_status;
                    DrawTextC(g, s, C_MUTED, RectF((REAL)Sc(20), (REAL)y, (REAL)(r.right - Sc(40)), (REAL)geom.rowH), 10.5f);
                    break;
                }
                const Result& res = g_macSpot.rows[i];
                bool sel = i == g_macSpot.sel;
                if (sel) FillRectRound(g, C_ACCENT, Sc(8), y + 2, r.right - Sc(16), geom.rowH - 4, 235);
                else if (i == g_macSpot.hot) FillRectRound(g, C_CONTROL, Sc(8), y + 2, r.right - Sc(16), geom.rowH - 4, 200);
                HICON ic = res.icon ? res.icon : KindIcon(res.kind, false);
                if (ic) DrawIconEx(mem, Sc(18), y + (geom.rowH - Sc(24)) / 2, ic, Sc(24), Sc(24), 0, nullptr, DI_NORMAL);
                COLORREF nameCol = sel ? RGB(0xFF, 0xFF, 0xFF) : C_TEXT;
                COLORREF detCol = sel ? RGB(0xFF, 0xFF, 0xFF) : C_MUTED;
                int detW = res.detail.empty() ? 0 : Sc(180);
                DrawTextC(g, res.name, nameCol,
                          RectF((REAL)Sc(54), (REAL)y, (REAL)(r.right - Sc(54) - Sc(16) - detW), (REAL)geom.rowH), 11.5f, sel);
                if (!res.detail.empty())
                    DrawTextC(g, res.detail, detCol,
                              RectF((REAL)(r.right - Sc(16) - detW), (REAL)y, (REAL)detW, (REAL)geom.rowH),
                              9.5f, false, StringAlignmentFar);
            }
        }
    }
    BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
    EndPaint(h, &ps);
}
static int MacSpotRowAt(int y) {
    MacSpotGeom geom = MacSpotLayout(g_scrW, g_scrH, MacSpotDisplayRows(), MacSpotScalePct());
    int rel = y - geom.pillH - Sc(5);
    if (rel < 0) return -1;
    int i = rel / geom.rowH;
    return i < (int)g_macSpot.rows.size() ? i : -1;
}
static LRESULT CALLBACK MacSpotProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: MacSpotPaint(h); return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) MacSpotHide();
        return 0;
    case WM_TIMER:                                                          // async file hits land in g_results
        if (w == 1 && IsWindowVisible(h) &&
            (g_results.size() != g_macSpot.lastResultCount || g_status != g_macSpot.lastStatus))
            MacSpotCopyRows(true);
        return 0;
    case WM_COMMAND:
        if (HIWORD(w) == EN_CHANGE && (HWND)l == g_macSpot.edit && !g_macSpot.updating)
            MacSpotRefresh();
        return 0;
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)w;
        SetTextColor(dc, C_TEXT);
        SetBkColor(dc, C_PANEL);
        static HBRUSH br = nullptr;
        static COLORREF brCol = 0;
        if (!br || brCol != C_PANEL) { if (br) DeleteObject(br); br = CreateSolidBrush(C_PANEL); brCol = C_PANEL; }
        return (LRESULT)br; }
    case WM_MOUSEMOVE: {
        int row = MacSpotRowAt((short)HIWORD(l));
        if (row != g_macSpot.hot) { g_macSpot.hot = row; InvalidateRect(h, nullptr, FALSE); }
        return 0; }
    case WM_LBUTTONUP: {
        int row = MacSpotRowAt((short)HIWORD(l));
        if (row >= 0) { g_macSpot.sel = row; MacSpotActivate(0); }
        return 0; }
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { MacSpotHide(); return 0; }
        if (w == VK_RETURN) { MacSpotActivate(0); return 0; }
        break;
    }
    return DefWindowProcW(h, m, w, l);
}
static bool MacSpotEnsureWindow() {
    if (g_macSpot.wnd) return true;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc); wc.lpfnWndProc = MacSpotProc; wc.hInstance = g_inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.lpszClassName = CLS_MACSPOT;
    RegisterClassExW(&wc);
    g_macSpot.wnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_MACSPOT, L"Spotlight",
                                    WS_POPUP | WS_CLIPCHILDREN, 0, 0, 680, 64, nullptr, nullptr, g_inst, nullptr);
    if (!g_macSpot.wnd) return false;
    g_macSpot.edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                     0, 0, 100, 32, g_macSpot.wnd, (HMENU)1, g_inst, nullptr);
    if (!g_macSpot.edit) { DestroyWindow(g_macSpot.wnd); g_macSpot.wnd = nullptr; return false; }
    HFONT font = CreateFontW(-Sc(20), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE,
                             g_themeFont.empty() ? L"Segoe UI" : g_themeFont.c_str());
    if (font) SendMessageW(g_macSpot.edit, WM_SETFONT, (WPARAM)font, TRUE);   // leaked once, like other shell fonts
    SendMessageW(g_macSpot.edit, EM_SETCUEBANNER, TRUE, (LPARAM)L"Search");
    g_macSpotEditOrig = (WNDPROC)SetWindowLongPtrW(g_macSpot.edit, GWLP_WNDPROC, (LONG_PTR)MacSpotEditProc);
    return true;
}
static void MacSpotlightShow(const std::wstring& prefill) {
    if (!MacThemeActive()) { ToggleLauncher(); return; }                    // never a dead end outside mac themes
    if (!MacSpotEnsureWindow()) { ToggleLauncher(); return; }
    HideMenu();                                                             // pill and start menu never stack
    g_macSpot.updating = true;
    SetWindowTextW(g_macSpot.edit, prefill.c_str());
    g_macSpot.updating = false;
    MacSpotRefresh();
    ShowWindow(g_macSpot.wnd, SW_SHOW);
    ForceForeground(g_macSpot.wnd);
    SetFocus(g_macSpot.edit);
    SendMessageW(g_macSpot.edit, EM_SETSEL, (WPARAM)prefill.size(), (LPARAM)prefill.size());
    SetTimer(g_macSpot.wnd, 1, 120, nullptr);                               // poll for async file hits
    InvalidateRect(g_macSpot.wnd, nullptr, FALSE);
}
static bool MacSpotlightToggle() {
    if (g_macSpot.wnd && IsWindowVisible(g_macSpot.wnd)) { MacSpotHide(); return true; }
    if (!MacSpotlightEnabled()) return false;                               // caller falls back to the launcher
    MacSpotlightShow();
    return true;
}

// ---- self-test (pure logic; no GUI, no registry writes) -------------------
static void V481MacSelfTest() {
    STAdd(L"");
    STAdd(L"4.81.0 macOS menu bar / Genie / Spotlight");
    // Setting defaults: absent = on only in mac themes, explicit wins.
    STCheck(MacSettingDefaultOn(true, 2) && !MacSettingDefaultOn(false, 2) &&
            MacSettingDefaultOn(false, 1) && !MacSettingDefaultOn(true, 0),
            L"mac settings default on only in mac themes (explicit 0/1 wins)", L"");
    int ms = MacGenieMs();
    STCheck(ms >= 120 && ms <= 900, L"Genie duration clamped to 120..900 ms", std::to_wstring(ms) + L" ms");
    // Menu label rects: ordered, non-overlapping, hit-test exact.
    {
        int widths[5] = { 30, 34, 42, 60, 36 };
        RECT rc[MAC_M_N];
        MacMenuRectsFromWidths(0, 28, widths, 18, rc);
        bool ordered = rc[MAC_M_STAR].left == 0 && rc[MAC_M_APP].left == 30 &&
                       rc[MAC_M_FILE].left == 190 && rc[MAC_M_HELP].right > rc[MAC_M_WINDOW].right;
        for (int i = 1; i < MAC_M_N; ++i) if (rc[i].left < rc[i - 1].right) ordered = false;
        STCheck(ordered, L"menu-bar label rects ordered and non-overlapping",
                L"help ends at " + std::to_wstring(rc[MAC_M_HELP].right));
        STCheck(MacMenuHit(rc, 10, 14) == MAC_M_STAR && MacMenuHit(rc, 100, 14) == MAC_M_APP &&
                MacMenuHit(rc, rc[MAC_M_FILE].left + 2, 14) == MAC_M_FILE &&
                MacMenuHit(rc, rc[MAC_M_HELP].right - 2, 14) == MAC_M_HELP &&
                MacMenuHit(rc, rc[MAC_M_HELP].right + 40, 14) == -1 &&
                MacMenuHit(rc, 100, 40) == -1,
                L"menu-bar hit test (star/app/File/Help/outside/below)", L"");
        RECT rc2[MAC_M_N];
        MacMenuRectsFromWidths(200, 28, widths, 18, rc2);                   // centred-group offset shifts everything
        STCheck(rc2[MAC_M_STAR].left == 200 && rc2[MAC_M_FILE].left == 390,
                L"menu-bar rects follow the start-rect offset", L"");
    }
    // Genie geometry endpoints, both directions.
    {
        RECT src = { 200, 150, 1000, 750 }, dst = { 560, 1000, 624, 1064 };   // window -> bottom dock icon
        MacQuad q0 = MacGenieSliceQuad(0.0, 0, 28, src, dst, true);
        MacQuad q0b = MacGenieSliceQuad(0.0, 27, 28, src, dst, true);
        STCheck(q0.p[0].x == src.left && q0.p[0].y == src.top && q0.p[1].x == src.right &&
                q0b.p[3].y == src.bottom,
                L"Genie t=0 tiles the window rect exactly", L"");
        MacQuad q1 = MacGenieSliceQuad(1.0, 0, 28, src, dst, true);
        MacQuad q1b = MacGenieSliceQuad(1.0, 27, 28, src, dst, true);
        STCheck(q1.p[0].x == dst.left && q1.p[1].x == dst.right && q1.p[0].y == dst.top &&
                q1b.p[3].y == dst.bottom,
                L"Genie t=1 is squeezed into the dock icon rect", L"");
        MacQuad r0 = MacGenieSliceQuad(0.0, 0, 28, src, dst, false);
        MacQuad r1 = MacGenieSliceQuad(1.0, 27, 28, src, dst, false);
        STCheck(r0.p[0].x == dst.left && r0.p[0].y == dst.top && r1.p[3].y == src.bottom &&
                r1.p[3].x == src.left,
                L"reverse Genie endpoints (dock -> window)", L"");
        // Mid-flight: bottom slice leads when minimizing to a bottom dock.
        double eTop = MacGenieSliceEase(0.4, 0, 28, true, true);
        double eBtm = MacGenieSliceEase(0.4, 27, 28, true, true);
        STCheck(eBtm > eTop && eTop >= 0.0 && eBtm <= 1.0,
                L"Genie funnel: dock-nearest slice leads", L"");
        // Monotonic suck for a middle slice, both directions.
        bool mono = true;
        double prev = -1;
        for (int i = 0; i <= 20; ++i) {
            double e = MacGenieSliceEase(i / 20.0, 14, 28, true, true);
            if (e < prev - 1e-9) mono = false;
            prev = e;
        }
        prev = 2;
        for (int i = 0; i <= 20; ++i) {
            double e = MacGenieSliceEase(i / 20.0, 14, 28, false, true);
            if (e > prev + 1e-9) mono = false;
            prev = e;
        }
        STCheck(mono, L"Genie slice progress is monotonic both ways", L"");
        STCheck(MacGenieAlpha(0.0, true) == 255 && MacGenieAlpha(1.0, true) == 40 &&
                MacGenieAlpha(0.0, false) == 40 && MacGenieAlpha(1.0, false) == 255,
                L"Genie alpha endpoints (fade into / out of the dock)", L"");
    }
    // Spotlight layout math.
    {
        MacSpotGeom a = MacSpotLayout(1920, 1080, 0, 100);
        STCheck(a.win.right - a.win.left == 680 && a.win.left == (1920 - 680) / 2 &&
                a.win.top == 1080 / 5 && a.win.bottom - a.win.top == a.pillH,
                L"Spotlight pill centred, upper fifth, pill-only height", L"");
        MacSpotGeom b = MacSpotLayout(1920, 1080, 8, 100);
        STCheck(b.win.bottom - b.win.top == b.pillH + 8 * b.rowH + 10 && b.win.bottom <= 1080 - 16,
                L"Spotlight grows by one row per result and stays on screen", L"");
        MacSpotGeom c = MacSpotLayout(800, 600, 8, 150);                    // small screen, 150% scaling
        STCheck(c.win.left >= 0 && c.win.right <= 800 && c.win.bottom <= 600,
                L"Spotlight clamps to a small scaled screen", L"");
    }
    STCheck(MAC_ID_WINLIST0 + 40 < 49000 && MAC_ID_THEME0 + 16 <= MAC_ID_APP_ABOUT,
            L"mac menu command IDs do not overlap", L"");
}
