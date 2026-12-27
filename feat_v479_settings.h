#pragma once
// ---- 4.79.0: settings function test (:settingstest, also run by --self-test) ----
// Drives every Settings-window toggle/choice through the exact apply functions a
// click uses (ST_ApplyToggle / ST_ApplyCycle), every hotkey binding through
// HKSet/HKClear, and a curated table of registry-backed settings that live
// outside the Settings window through their persistence layer. Each item is set
// to a non-default/alternate value, asserted in memory (ST_Value / globals) and
// read back from the registry, then restored and asserted restored.
//
// Non-destructive contract: before anything is touched, every value under
// HKCU\Software\StarDesktop (name, type, raw bytes - including which values are
// ABSENT) and the autostart Run value are snapshotted; a scope guard restores
// that snapshot on every exit path, deleting values the test created and
// rewriting values it changed. In-memory globals are likewise snapshotted and
// re-applied. Two rows are deliberately NOT driven (see docs/settings-test.md):
//   - Desktop row 24 (auto-allow location): turning it on writes system-wide
//     location-consent keys that cannot be restored exactly.
//   - Desktop row 20 (Remote Companion) IS driven, but only the persisted
//     toggle; the listener thread is stopped again immediately and its bind
//     success is not asserted (live-server behaviour is untestable under Wine).
// Button rows (restart, cache flush, network repair, pickers, About) are
// actions, not settings, and are never invoked by the test.

// SettingsTestResult is defined in main.cpp (the :settingstest handler needs the complete type).
static void SettingsTestNote(SettingsTestResult& r, const std::wstring& what) {
    if (!r.failures.empty()) r.failures += L"; ";
    r.failures += what;
}

// ---- registry snapshot/restore (values only; subkeys such as RecentByApp are
// never written by any settings apply path and are left untouched) ----
struct RegValSnap { std::wstring name; DWORD type = 0; std::vector<BYTE> data; };
struct RegKeySnap {
    std::wstring path;                       // HKCU-relative
    bool existed = false;
    std::vector<RegValSnap> vals;
    // single-value mode (autostart Run value): only this value is managed
    std::wstring onlyValue; bool onlyMode = false;
};
static bool RegSnapTake(RegKeySnap& s) {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, s.path.c_str(), 0, KEY_READ, &k) != ERROR_SUCCESS) {
        s.existed = false; s.vals.clear(); return true;   // absent key is a valid snapshot
    }
    s.existed = true; s.vals.clear();
    for (DWORD i = 0;; ++i) {
        wchar_t name[512]; DWORD nlen = 512, type = 0, dlen = 0;
        LONG rc = RegEnumValueW(k, i, name, &nlen, nullptr, &type, nullptr, &dlen);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS) { RegCloseKey(k); return false; }
        if (s.onlyMode && _wcsicmp(name, s.onlyValue.c_str()) != 0) continue;
        RegValSnap v; v.name = name; v.type = type; v.data.resize(dlen);
        DWORD got = dlen;
        if (RegQueryValueExW(k, name, nullptr, &type, v.data.empty() ? nullptr : v.data.data(), &got) != ERROR_SUCCESS) {
            RegCloseKey(k); return false;
        }
        v.data.resize(got);
        s.vals.push_back(std::move(v));
    }
    RegCloseKey(k);
    return true;
}
static bool RegSnapRestore(const RegKeySnap& s) {
    HKEY k = nullptr;
    if (!s.existed && !s.onlyMode) {
        // key did not exist before: remove it if the test created it
        RegDeleteKeyW(HKEY_CURRENT_USER, s.path.c_str());
        return RegOpenKeyExW(HKEY_CURRENT_USER, s.path.c_str(), 0, KEY_READ, &k) != ERROR_SUCCESS;
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER, s.path.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return false;
    bool ok = true;
    if (s.onlyMode) {
        RegDeleteValueW(k, s.onlyValue.c_str());
    } else {
        // delete every current value, then rewrite the snapshot exactly
        std::vector<std::wstring> cur;
        for (DWORD i = 0;; ++i) {
            wchar_t name[512]; DWORD nlen = 512;
            if (RegEnumValueW(k, i, name, &nlen, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            cur.push_back(name);
        }
        for (auto& n : cur) if (RegDeleteValueW(k, n.c_str()) != ERROR_SUCCESS) ok = false;
    }
    for (auto& v : s.vals)
        if (RegSetValueExW(k, v.name.c_str(), 0, v.type, v.data.empty() ? nullptr : v.data.data(),
                           (DWORD)v.data.size()) != ERROR_SUCCESS) ok = false;
    RegCloseKey(k);
    return ok;
}
static bool RegSnapMatches(const RegKeySnap& s) {
    RegKeySnap now; now.path = s.path; now.onlyValue = s.onlyValue; now.onlyMode = s.onlyMode;
    if (!RegSnapTake(now)) return false;
    if (now.existed != s.existed && !s.onlyMode) return false;
    if (now.vals.size() != s.vals.size()) return false;
    for (auto& a : s.vals) {
        bool found = false;
        for (auto& b : now.vals)
            if (_wcsicmp(a.name.c_str(), b.name.c_str()) == 0) { found = (a.type == b.type && a.data == b.data); break; }
        if (!found) return false;
    }
    return true;
}
static bool RegValuePresent(const wchar_t* name, DWORD* dwordOut = nullptr) {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REGKEY, 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
    DWORD type = 0, v = 0, sz = sizeof(v);
    // size first: a REG_MULTI_SZ (DockCfg) is longer than a DWORD and a 4-byte
    // buffer query fails with ERROR_MORE_DATA even though the value exists
    LONG rc = RegQueryValueExW(k, name, nullptr, &type, nullptr, &sz);
    if (rc == ERROR_SUCCESS && type == REG_DWORD && sz == sizeof(v))
        rc = RegQueryValueExW(k, name, nullptr, &type, (LPBYTE)&v, &sz);
    RegCloseKey(k);
    if (rc != ERROR_SUCCESS) return false;
    if (dwordOut) *dwordOut = (type == REG_DWORD && sz == sizeof(v)) ? v : 0xFFFFFFFFu;
    return true;
}
static void RegDeleteValueNamed(const wchar_t* name) {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REGKEY, 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS) {
        RegDeleteValueW(k, name); RegCloseKey(k);
    }
}

// Dock floating flag has no getter in the settings surface; declared here,
// defined with the dock getters in main.cpp.
static bool DockGetFloating();
static void DockSetFloating(bool on);

// ---- in-memory globals snapshot ----
struct SettingsGlobalsSnap {
    int themeMode, fmMode, lang, menuUserW, menuUserH, recentCount, widgetsOn;
    int barH, barHBeforeMetro, barOpacity, barSaved, barScheme;
    int vdCount, vdCur, islandPos, islandStyle, updateState;
    int dimDelayMs, dimOpacityPct;
    bool accentFollow, dnd, thumbOn, preview, dragSnap;
    bool metro, win7, xp, vista, win11, win10;
    bool barTop, autoHide, barHidden, barThemeOn;
    bool autoRestart, hangRestart, safeShellExt, overlaysOff, updateCheck;
    bool islandOn, swFlip3D, metroDesk, teslaDesk, powerGuard, instantPowerOn, smoothScroll;
    bool ptGrabMoveOn, ptFindMyMouseOn, ptHighlightOn, ptCrosshairOn, ptAotBorderOn;
    bool muelleOn, muelleMascotOn; int muelleTheme;
    bool searchOnLaunch, ctrlVolAdjust, remoteServerOn, autoAllowLocation;
    bool dimOn, dimLoaded;
    bool dockFloating;
    // 4.80.0 era-theme state (the theme cycle row drives ThemeApply)
    int themeId, themeLabelStyle, themeStartStyle, themeBtnStyle, barSkin, menuScheme, menuMode, wallKind, wallGradDir;
    bool barCenter, barAero, menuAero, dockMag, dockOn;
    COLORREF barCustom, menuCustom, wallColor, wallGradA, wallGradB;
    std::wstring themeFont;
    DWORD hk[HK_N];
    std::wstring updateUrl;
    std::map<HWND, int> vdOf;
    std::map<HWND, ULONGLONG> vdHid;
};
static SettingsGlobalsSnap SettingsSnapGlobals() {
    SettingsGlobalsSnap s;
    s.themeMode = g_themeMode; s.fmMode = g_fmMode; s.lang = g_lang;
    s.menuUserW = g_menuUserW; s.menuUserH = g_menuUserH; s.recentCount = g_recentCount;
    s.widgetsOn = g_widgetsOn;
    s.barH = g_barH; s.barHBeforeMetro = g_barHBeforeMetro;
    s.barOpacity = g_barOpacity; s.barSaved = g_barSaved; s.barScheme = g_barScheme;
    s.vdCount = g_vdCount; s.vdCur = g_vdCur; s.islandPos = g_islandPos; s.islandStyle = g_islandStyle;
    s.updateState = g_updateState;
    s.dimDelayMs = g_dimWinDelayMs; s.dimOpacityPct = g_dimWinOpacityPct;
    s.accentFollow = g_accentFollow; s.dnd = g_dnd; s.thumbOn = g_thumbOn;
    s.preview = g_preview; s.dragSnap = g_dragSnap;
    s.metro = g_metro; s.win7 = g_win7; s.xp = g_xp; s.vista = g_vista; s.win11 = g_win11; s.win10 = g_win10;
    s.barTop = g_barTop; s.autoHide = g_autoHide; s.barHidden = g_barHidden; s.barThemeOn = g_barThemeOn;
    s.autoRestart = g_autoRestart; s.hangRestart = g_hangRestart;
    s.safeShellExt = g_safeShellExt; s.overlaysOff = g_overlaysOff; s.updateCheck = g_updateCheck;
    s.islandOn = g_islandOn; s.swFlip3D = g_swFlip3D; s.metroDesk = g_metroDesk; s.teslaDesk = g_teslaDesk;
    s.ptGrabMoveOn = g_ptGrabMoveOn; s.ptFindMyMouseOn = g_ptFindMyMouseOn;
    s.ptHighlightOn = g_ptHighlightOn; s.ptCrosshairOn = g_ptCrosshairOn; s.ptAotBorderOn = g_ptAotBorderOn;
    s.muelleOn = g_muelleOn; s.muelleMascotOn = g_muelleMascotOn; s.muelleTheme = g_muelleTheme;
    s.powerGuard = g_powerGuard; s.instantPowerOn = g_instantPowerOn; s.smoothScroll = g_smoothScroll;
    s.searchOnLaunch = g_searchOnLaunch; s.ctrlVolAdjust = g_ctrlVolAdjust;
    s.remoteServerOn = g_remoteServerOn; s.autoAllowLocation = g_autoAllowLocation;
    s.dimOn = g_dimWinOn; s.dimLoaded = g_dimWinLoaded;
    s.dockFloating = DockGetFloating();
    s.themeId = g_themeId; s.themeLabelStyle = g_themeLabelStyle;
    s.themeStartStyle = g_themeStartStyle; s.themeBtnStyle = g_themeBtnStyle;
    s.barSkin = g_barSkin; s.menuScheme = g_menuScheme; s.menuMode = g_menuMode;
    s.wallKind = g_wallKind; s.wallGradDir = g_wallGradDir;
    s.barCenter = g_barCenter; s.barAero = g_barAero; s.menuAero = g_menuAero;
    s.dockMag = DockGetMag(); s.dockOn = DockAnyOnFwd();
    s.barCustom = g_barCustom; s.menuCustom = g_menuCustom;
    s.wallColor = g_wallColor; s.wallGradA = g_wallGradA; s.wallGradB = g_wallGradB;
    s.themeFont = g_themeFont;
    for (int i = 0; i < HK_N; ++i) s.hk[i] = g_hk[i];
    s.updateUrl = g_updateUrl;
    s.vdOf = g_vdOf; s.vdHid = g_vdHid;
    return s;
}
static void SettingsRestoreGlobals(const SettingsGlobalsSnap& s) {
    // Stop anything the test may have started before putting state back.
    if (!s.remoteServerOn && g_remoteServerOn) { g_remoteServerOn = false; RemoteServerStop(); }
    if (!s.dimOn && g_dimWinOn) DimWinStop(true);
    if (!s.ptCrosshairOn && g_ptCrosshairOn) PtCrosshairApply(false);
    if (!s.muelleOn && g_muelleOn) MuelleApply(false, false);
    g_themeMode = s.themeMode; g_fmMode = s.fmMode; g_lang = s.lang;
    g_menuUserW = s.menuUserW; g_menuUserH = s.menuUserH; g_recentCount = s.recentCount;
    g_widgetsOn = s.widgetsOn;
    g_barH = s.barH; g_barHBeforeMetro = s.barHBeforeMetro;
    g_barOpacity = s.barOpacity; g_barSaved = s.barSaved; g_barScheme = s.barScheme;
    g_vdCount = s.vdCount; g_vdCur = s.vdCur; g_islandPos = s.islandPos; g_islandStyle = s.islandStyle;
    if (g_updateState == 1 && s.updateState != 1) g_updateState = s.updateState;
    g_dimWinDelayMs = s.dimDelayMs; g_dimWinOpacityPct = s.dimOpacityPct;
    g_accentFollow = s.accentFollow; g_dnd = s.dnd; g_thumbOn = s.thumbOn;
    g_preview = s.preview; g_dragSnap = s.dragSnap;
    g_metro = s.metro; g_win7 = s.win7; g_xp = s.xp; g_vista = s.vista; g_win11 = s.win11; g_win10 = s.win10;
    g_barTop = s.barTop; g_autoHide = s.autoHide; g_barHidden = s.barHidden; g_barThemeOn = s.barThemeOn;
    g_autoRestart = s.autoRestart; g_hangRestart = s.hangRestart;
    g_safeShellExt = s.safeShellExt; g_overlaysOff = s.overlaysOff; g_updateCheck = s.updateCheck;
    g_islandOn = s.islandOn; g_swFlip3D = s.swFlip3D; g_metroDesk = s.metroDesk; g_teslaDesk = s.teslaDesk;
    g_ptGrabMoveOn = s.ptGrabMoveOn; g_ptFindMyMouseOn = s.ptFindMyMouseOn;
    g_ptHighlightOn = s.ptHighlightOn; g_ptCrosshairOn = s.ptCrosshairOn; g_ptAotBorderOn = s.ptAotBorderOn;
    g_muelleOn = s.muelleOn; g_muelleMascotOn = s.muelleMascotOn; g_muelleTheme = s.muelleTheme;
    g_powerGuard = s.powerGuard; g_instantPowerOn = s.instantPowerOn; g_smoothScroll = s.smoothScroll;
    g_searchOnLaunch = s.searchOnLaunch; g_ctrlVolAdjust = s.ctrlVolAdjust;
    g_remoteServerOn = s.remoteServerOn; g_autoAllowLocation = s.autoAllowLocation;
    g_dimWinOn = s.dimOn; g_dimWinLoaded = s.dimLoaded;
    DockSetFloating(s.dockFloating);
    g_themeId = s.themeId; g_themeLabelStyle = s.themeLabelStyle;
    g_themeStartStyle = s.themeStartStyle; g_themeBtnStyle = s.themeBtnStyle;
    g_barSkin = s.barSkin; g_menuScheme = s.menuScheme; g_menuMode = s.menuMode;
    g_wallKind = s.wallKind; g_wallGradDir = s.wallGradDir;
    g_barCenter = s.barCenter; g_barAero = s.barAero; g_menuAero = s.menuAero;
    g_barCustom = s.barCustom; g_menuCustom = s.menuCustom;
    g_wallColor = s.wallColor; g_wallGradA = s.wallGradA; g_wallGradB = s.wallGradB;
    g_themeFont = s.themeFont;
    DockSetMag(s.dockMag); DockShow(s.dockOn); FreeWallCache();
    for (int i = 0; i < HK_N; ++i) g_hk[i] = s.hk[i];
    g_vdOf = s.vdOf; g_vdHid = s.vdHid;
    g_updateUrl = s.updateUrl;
    if (s.vdCount >= 2) VdReconcile();   // window visibility back in line with the restored desktop map
    if (s.dimOn) DimWinStart();                 // was on before: leave it running as found
    if (s.remoteServerOn) RemoteServerStart();
    if (s.muelleOn) MuelleApply(true, false);
    RefreshTheme(); ApplyBarSettings();
    if (g_desktop) InvalidateRect(g_desktop, nullptr, FALSE);
    if (g_islandWnd && !s.islandOn) ShowWindow(g_islandWnd, SW_HIDE);
}

// Registry key each Settings row persists to (nullptr = no single DWORD:
// autostart lives in the Run key, dock rows persist inside DockCfg, bar
// transparency writes BarOpacity/BarOpacitySaved, menu size writes a pair).
static const wchar_t* SettingsRowRegKey(int tab, int row) {
    if (tab == 0) switch (row) {
        case 0: return L"ThemeMode"; case 1: return L"AccentFollow"; case 2: return L"Dnd";
        case 3: return L"TaskbarPreviews"; case 4: return L"Previews"; case 5: return L"DragSnap";
        case 6: return L"FileManagerMode"; case 7: return L"Lang"; case 10: return L"RecentCount";
        case 11: return L"UIMode"; case 13: return L"ThemeId"; case 14: return L"ThemeSound"; default: return nullptr;
    }
    if (tab == 1) switch (row) {
        case 0: return L"BarHeight"; case 1: return L"BarTop"; case 2: return L"AutoHide";
        case 4: return L"BarThemeOn"; case 5: return L"VdCount"; default: return nullptr;
    }
    if (tab == 2) switch (row) {
        case 0: return L"AutoRestart"; case 1: return L"HangRestart"; case 2: return L"SafeShellExt";
        case 3: return L"Overlays"; case 5: return L"UpdateCheck"; case 9: return L"IslandOn";
        case 10: return L"AltTabFlip3D"; case 11: return L"MetroDesk"; case 12: return L"PowerGuard";
        case 13: return L"InstantPowerOn"; case 14: return L"SmoothScroll";
        case 16: return L"SearchOnLaunch"; case 17: return L"CtrlVolAdjust";
        case 18: return L"IslandPos"; case 19: return L"IslandStyle";
        case 20: return L"RemoteCompanion"; case 24: return L"AutoAllowLocation";
        case 26: return L"DimWindows"; case 27: return L"TeslaDeck";
        case 28: return L"GrabMoveOn"; case 29: return L"PtFindMyMouse";
        case 30: return L"PtMouseHighlight"; case 31: return L"PtCrosshair";
        case 32: return L"PtAotBorder"; case 33: return L"MuelleDockOn";
        case 34: return L"MuelleMascotOn"; default: return nullptr;
    }
    return nullptr;
}
// Expected persisted DWORD for a row showing value v (only where it is a plain
// function of v; -1 = do not assert the exact number, presence only).
static long long SettingsRowExpectedDword(int tab, int row, int v) {
    if (tab == 1 && row == 0) { static const int bh[6] = { 32, 40, 48, 56, 64, 80 }; return bh[v < 6 ? v : 1]; }
    if (tab == 1 && row == 1) return v == 0 ? 1 : 0;                 // BarTop
    if (tab == 1 && row == 5) return v + 1;                          // VdCount
    if (tab == 0 && row == 10) { static const int rc[5] = { 0, 3, 6, 9, 12 }; return rc[v < 5 ? v : 2]; }
    if (tab == 2 && row == 3) return v;                              // Overlays: UI on = 1
    return v;
}

static SettingsTestResult SettingsTestRun() {
    SettingsTestResult r;
    // Inventory total: 49 Settings-window settings (General, Taskbar, Desktop + PowerToys + Muelle)
    // + 45 hotkeys + registry-only settings table below. docs/settings-test.md
    // carries the full classified list; keep this number in sync with it.
    r.inventoried = 49 + HK_N;   // 4.86.0: +2 Muelle Liquid-Glass Dock & Mascot Companion toggles

    RegKeySnap snapMain; snapMain.path = REGKEY;
    RegKeySnap snapRun; snapRun.path = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    snapRun.onlyMode = true; snapRun.onlyValue = L"StarDesktop";
    if (!RegSnapTake(snapMain) || !RegSnapTake(snapRun)) {
        SettingsTestNote(r, L"registry snapshot failed - test not run");
        return r;
    }
    SettingsGlobalsSnap gs = SettingsSnapGlobals();
    g_updateUrl.clear();   // toggling UpdateCheck in the test must not start a live network check
    struct Guard {
        const RegKeySnap& a; const RegKeySnap& b; const SettingsGlobalsSnap& g; bool done = false;
        ~Guard() { if (!done) { SettingsRestoreGlobals(g); RegSnapRestore(a); RegSnapRestore(b); } }
    } guard{ snapMain, snapRun, gs };

    // ---- 1. Dim Windows default (4.79.0): absent = off, explicit 1 = on ----
    {
        RegDeleteValueNamed(L"DimWindows");
        g_dimWinLoaded = false; g_dimWinOn = true;      // poison in-memory state
        DimWinLoadSettings();
        if (!g_dimWinOn && ST_Value(2, 26) == 0) ++r.dimOk;
        else SettingsTestNote(r, L"DimWindows absent value is not off");
        RegSetDword(L"DimWindows", 1);                  // explicit opt-in must survive
        g_dimWinLoaded = false; DimWinLoadSettings();
        if (g_dimWinOn && ST_Value(2, 26) == 1) ++r.dimOk;
        else SettingsTestNote(r, L"explicit DimWindows=1 not honoured");
        RegSetDword(L"DimWindows", 0);
        g_dimWinLoaded = false; DimWinLoadSettings();
        if (!g_dimWinOn) ++r.dimOk; else SettingsTestNote(r, L"explicit DimWindows=0 not honoured");
        // delay/opacity clamping through the save/load round-trip
        g_dimWinDelayMs = DimWinClampDelayMs(999999); g_dimWinOpacityPct = DimWinClampOpacityPct(3);
        DimWinSaveSettings(); g_dimWinLoaded = false; DimWinLoadSettings();
        if (g_dimWinDelayMs == 60000 && g_dimWinOpacityPct == 10) ++r.dimOk;
        else SettingsTestNote(r, L"DimWindows delay/opacity clamp round-trip");
        DimWinStop(true);
    }

    // ---- 2. Every Settings-window toggle/choice via the UI apply path ----
    for (int tab = 0; tab < 3; ++tab) {
        int n = ST_RowCount(tab);
        for (int row = 0; row < n; ++row) {
            const SetRow& sr = ST_ROWS[tab][row];
            if (sr.type == 1) continue;                              // button = action, not a setting
            if (tab == 2 && row == 24) continue;                     // location consent: untestable, see header
            ++r.uiTested;
            std::wstring name = Tr(sr.label);
            int orig = ST_Value(tab, row);
            bool ok = true;
            if (sr.type == 0) {
                ST_ApplyToggle(tab, row);
                int flipped = ST_Value(tab, row);
                ok = ok && flipped == (orig ? 0 : 1);
                // persisted?
                if (tab == 2 && row == 15) ok = ok && (AutoStartEnabled() == (flipped != 0));
                else if (tab == 1 && row == 3) { DWORD d = 0; ok = ok && RegValuePresent(L"BarOpacity", &d) && (int)d == g_barOpacity; }
                else if (tab == 2 && row == 23) ok = ok && RegValuePresent(L"DockCfg");
                else if (const wchar_t* key = SettingsRowRegKey(tab, row)) {
                    DWORD d = 0; ok = ok && RegValuePresent(key, &d) && (long long)d == SettingsRowExpectedDword(tab, row, flipped);
                }
                ST_ApplyToggle(tab, row);                            // toggle back
                ok = ok && ST_Value(tab, row) == orig;
                if (tab == 2 && row == 20) RemoteServerStop();       // never leave a listener behind
            } else {
                int opts = sr.nOpts;
                if (opts < 2) { ok = false; }
                else {
                    // walk the whole cycle: every value shown, persisted, back to start
                    for (int step = 1; step <= opts; ++step) {
                        ST_ApplyCycle(tab, row);
                        int expect = (orig + step) % opts;
                        if (ST_Value(tab, row) != expect) ok = false;
                        if (const wchar_t* key = SettingsRowRegKey(tab, row)) {
                            DWORD d = 0;
                            if (!RegValuePresent(key, &d) || (long long)d != SettingsRowExpectedDword(tab, row, expect)) ok = false;
                        } else if (tab == 0 && row == 9) {           // menu size pair
                            DWORD w = 0, h = 0;
                            if (!RegValuePresent(L"MenuSizeW", &w) || !RegValuePresent(L"MenuSizeH", &h)) ok = false;
                            else if (expect == 0 ? (w != 0 || h != 0)
                                                 : ((int)w != MENU_PRESET_W[expect - 1] || (int)h != MENU_PRESET_H[expect - 1])) ok = false;
                        } else if (tab == 2 && (row == 21 || row == 22)) {
                            if (!RegValuePresent(L"DockCfg")) ok = false;
                        }
                    }
                    ok = ok && ST_Value(tab, row) == orig;
                }
            }
            if (ok) ++r.uiPassed; else SettingsTestNote(r, L"Settings row: " + name);
        }
    }

    // ---- 3. Every hotkey binding: rebind, clear, reset-to-default ----
    for (int i = 0; i < HK_N; ++i) {
        ++r.hkTested;
        DWORD orig = g_hk[i];
        bool ok = true;
        HKSet(i, VK_F24, HK_SHIFT | HK_CTRL);                        // a binding nobody ships
        UINT vk = 0; int mods = 0; HKEffective(i, vk, mods);
        DWORD d = 0;
        ok = ok && vk == VK_F24 && mods == (HK_SHIFT | HK_CTRL)
             && RegValuePresent(HK_TABLE[i].key, &d) && d == g_hk[i];
        HKClear(i);                                                 // switched off
        HKEffective(i, vk, mods);
        ok = ok && vk == 0 && RegValuePresent(HK_TABLE[i].key, &d) && d == 0;
        // restore the exact original (HK_UNSET means "shipped default")
        g_hk[i] = orig; RegSetDword(HK_TABLE[i].key, orig);
        HKEffective(i, vk, mods);
        UINT evk = 0; int emods = 0;
        if (orig == HK_UNSET) { evk = HK_TABLE[i].vk; emods = HK_TABLE[i].mods; }
        else if (orig != 0) { evk = orig & 0xFFFFu; emods = (int)((orig >> 16) & 0xFFu); }
        ok = ok && vk == evk && mods == emods && g_hk[i] == orig;
        if (ok) ++r.hkPassed;
        else SettingsTestNote(r, std::wstring(L"Hotkey: ") + HK_TABLE[i].key);
    }

    // ---- 4. Registry-backed settings outside the Settings window ----
    // Persistence + alternate/boundary values through RegSetDword/RegGetDword
    // (the layer every apply path for these writes through). Effect-level
    // behaviour for the ones with live side effects is listed untestable in
    // docs/settings-test.md; this asserts they persist and read back exactly.
    struct RegSetting { const wchar_t* key; DWORD alt; DWORD boundary; };
    static const RegSetting kRegSettings[] = {
        { L"Accent", 0x112233, 0xFFFFFF }, { L"AeroTint", 40, 100 },
        { L"Animations", 0, 1 }, { L"AutoMuteLock", 1, 0 }, { L"AutoTheme", 1, 0 },
        { L"BarAero", 1, 0 }, { L"BarCenter", 1, 0 }, { L"BarCustom", 0x445566, 0 },
        { L"BarOpacitySaved", 55, 10 }, { L"BarScheme", 8, 9 }, { L"BarSkin", 3, 0 },
        { L"BarWeather", 1, 0 }, { L"ClockSeconds", 1, 0 }, { L"DndFullscreen", 1, 0 },
        { L"EcoIdle", 15, 0 }, { L"EyeBreak", 1, 0 }, { L"FlashBringToTop", 1, 0 },
        { L"GameMode", 1, 0 }, { L"GroupTasks", 0, 1 }, { L"MenuAero", 1, 0 },
        { L"MenuCustom", 0x223344, 0 }, { L"MenuMode", 2, 0 }, { L"MenuOpacity", 60, 40 },
        { L"MenuScheme", 5, 0 }, { L"NightLight", 1, 0 }, { L"PreventOffscreen", 1, 0 },
        { L"SecMonMode", 1, 0 }, { L"SecTasks", 0, 1 }, { L"ShiftAlt", 1, 0 },
        { L"SlideshowMinutes", 30, 1 }, { L"StartIcon", 2, 0 }, { L"TaskbarFlash", 0, 1 },
        { L"TextExpander", 1, 0 }, { L"ThemeAutoSys", 1, 0 }, { L"VdHud", 0, 1 },
        { L"VdSlideAnim", 0, 1 }, { L"WallGradDir", 3, 0 }, { L"WallKind", 2, 0 },
        { L"WallpaperFollow", 1, 0 }, { L"WallpaperMode", 4, 0 }, { L"Widget24", 1, 0 },
        { L"WidgetTimerMins", 45, 1 }, { L"ClipAutoExpire", 60, 0 },
        { L"ContentIndexCapMB", 512, 64 }, { L"ContentIndexReconcileMinutes", 30, 5 },
        { L"SearchWatchRescanMinutes", 20, 1 },
        { L"AbCapacity", 12, 1 }, { L"AbChat", 0, 1 }, { L"AbClipSync", 1, 0 },
        { L"AbConfetti", 0, 1 }, { L"AbHttps", 1, 0 }, { L"AbMdns", 1, 0 },
        { L"AbPinInQr", 1, 0 }, { L"AbUploads", 0, 1 }, { L"AbWhitelist", 1, 0 },
        { L"AbDragFlyout", 0, 1 }, { L"IndexServerPort", 8978, 1024 },
        { L"IndexServerTlsPort", 8979, 1025 },
        { L"ThemeAccentOverride", 0x0A84FF, 0x000000 },   // 4.80.0
        { L"MacMenuBar", 0, 1 }, { L"MacGenie", 0, 1 },          // 4.81.0
        { L"MacGenieMs", 500, 120 }, { L"MacSpotlightPill", 0, 1 },
        { L"ContentIndexUsnOn", 0, 1 }, { L"ContentIndexUsnPollMs", 3000, 250 },
        { L"GraphLoopbackPort", 8978, 0 }, { L"AbExtTokenDays", 7, 0 },
        { L"ReplOn", 1, 0 }, { L"ReplIntervalMin", 30, 1 },   // 4.82.0
        { L"MacGenieExternal", 0, 1 }, { L"MacGenieExternalHide", 1, 0 },
    };
    for (const RegSetting& s : kRegSettings) {
        ++r.regTested; ++r.inventoried;
        bool ok = true;
        RegSetDword(s.key, s.alt);
        ok = ok && RegGetDword(s.key, 0xDEADBEEF) == s.alt;
        RegSetDword(s.key, s.boundary);
        ok = ok && RegGetDword(s.key, 0xDEADBEEF) == s.boundary;
        if (ok) ++r.regPassed;
        else SettingsTestNote(r, std::wstring(L"Registry setting: ") + s.key);
    }
    // String settings round-trip (alternate + empty boundary).
    static const wchar_t* kStrSettings[] = {
        L"FileManager", L"SearchUncRoots", L"SearchExcludeDirs", L"StartIconPath",
        L"UpdateUrl", L"WxPlace", L"WallFeed", L"NtpHost", L"IndexRemoteHost",
        L"IndexUsers481",   // 4.81.0 central-index user store (hashes only)
        L"ReplPeers", L"ReplHostId", L"ReplTokens482",   // 4.82.0 replication
    };
    for (const wchar_t* key : kStrSettings) {
        ++r.regTested; ++r.inventoried;
        RegSetStr(key, L"sd479-settingstest");
        bool ok = RegGetStr(key) == L"sd479-settingstest";
        RegSetStr(key, L"");
        ok = ok && RegGetStr(key).empty();
        if (ok) ++r.regPassed;
        else SettingsTestNote(r, std::wstring(L"Registry string setting: ") + key);
    }

    // ---- restore everything and verify ----
    SettingsRestoreGlobals(gs);
    bool regOk = RegSnapRestore(snapMain) && RegSnapRestore(snapRun);
    guard.done = true;
    r.restored = regOk && RegSnapMatches(snapMain) && RegSnapMatches(snapRun)
              && ST_Value(2, 26) == (gs.dimOn ? 1 : 0);
    if (!r.restored) SettingsTestNote(r, L"restore verification");
    return r;
}
static std::wstring SettingsTestSummary(const SettingsTestResult& r) {
    std::wstring s = L"Inventoried " + std::to_wstring(r.inventoried) + L" settings. "
        + L"Settings window " + std::to_wstring(r.uiPassed) + L"/" + std::to_wstring(r.uiTested)
        + L", hotkeys " + std::to_wstring(r.hkPassed) + L"/" + std::to_wstring(r.hkTested)
        + L", registry settings " + std::to_wstring(r.regPassed) + L"/" + std::to_wstring(r.regTested)
        + L", dim-default " + std::to_wstring(r.dimOk) + L"/4, restored "
        + (r.restored ? L"exactly" : L"FAILED") + L".";
    if (!r.failures.empty()) s += L" Failures: " + r.failures;
    return s;
}
