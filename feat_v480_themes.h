#pragma once
// ---- 4.80.0: RetroBar + macOS era themes (clean-room, procedural painting) ----
// One theme switch changes layout + metrics + font + icon-label style +
// wallpaper suggestion together, in a single repaint. Everything is drawn
// procedurally (bevels, gradients, orbs) - no RetroBar code/assets (GPL), no
// Apple/Microsoft bitmaps or logos; the macOS menu bar uses a star glyph.
//
// Honest limits: StarDesktop rethemes only its own surfaces (taskbar/menu
// bar, start menu/launcher presentation, desktop labels, dock). Other apps'
// window titlebars/buttons are NOT rethemed. The macOS menu labels
// (File/Edit/View/Window/Help) are presentation only - they do not drive the
// foreground app's real menus. Genie minimize is not implemented.
//
// Registry: ThemeId, ThemeAccentOverride (0xFFFFFFFF = none),
// ThemeAccent<id> (per-theme accent), ThemeSound (0/1),
// ThemeSavedLayout (the pre-theme layout snapshot, restored by theme 0).

static void SetBarHeight(int h, bool save);          // defined with the bar
static void DockShow(bool on);                       // defined with the dock
static bool DockGetMag(); static void DockSetMag(bool on);
static bool DockAnyOnFwd();
static void MenuTakeOwn();                           // defined with the look panel
static int  DockGetEdge(); static void DockSetStyle(int s); static void DockSetEdge(int e);
static void RegDeleteValueNamed(const wchar_t* name);   // defined in feat_v479_settings.h

struct EraTheme {
    const wchar_t* name; const wchar_t* key;
    int uiMode, skin, center, barTop, barH, themeMode;
    COLORREF barCustom, menuCustom, accent, wallA, wallB;
    bool barAero, menuAero;
    const wchar_t* font;
    int labelStyle;    // 0 transparent+shadow, 1 classic opaque, 2 macOS pill
    int startStyle;    // 0 glyph tile, 1 classic "Start" button, 2 orb, 3 macOS menu bar, 4 XP Luna "start" pill
    int btnStyle;      // 0 flat, 1 raised/sunken bevel, 2 glass, 3 macOS
    int dockStyle;     // -1 leave dock alone, else DockSetStyle value + show dock
    int dockEdge; bool dockMag;
    bool teslaDeck;    // 4.84.0: Tesla Open Deck desktop dashboard style
    bool metroDesk;    // 4.86.0: Windows 8 Metro desktop live tiles
    bool muelleDock;   // 4.86.0: Muelle Liquid-Glass dock
    int  muelleTheme;  // 0 auto, 1 dark glass, 2 light glass
};
static const EraTheme g_eraThemes[] = {
    { L"StarDesktop (default)", L"default", 0, 0, 0, 0, 40, 0,
      RGB(0x28,0x20,0x18), RGB(0x18,0x20,0x28), RGB(0xFF,0x8C,0x00), RGB(0x14,0x1E,0x30), RGB(0x24,0x3B,0x55),
      false, false, L"Segoe UI", 0, 0, 0, -1, 0, false, false, false, false, 0 },
    { L"Windows 95/98/Me classic", L"win95", 0, 0, 0, 0, 32, 1,
      RGB(0xC0,0xC0,0xC0), RGB(0xC0,0xC0,0xC0), RGB(0x00,0x00,0x80), RGB(0x00,0x80,0x80), RGB(0x00,0x80,0x80),
      false, false, L"MS Sans Serif", 1, 1, 1, -1, 0, false, false, false, false, 0 },
    { L"Windows 2000", L"win2000", 0, 0, 0, 0, 32, 1,
      RGB(0xD4,0xD0,0xC8), RGB(0xD4,0xD0,0xC8), RGB(0x0A,0x24,0x6A), RGB(0x3A,0x6E,0xA5), RGB(0x3A,0x6E,0xA5),
      false, false, L"Tahoma", 1, 1, 1, -1, 0, false, false, false, false, 0 },
    { L"Windows XP - Luna Blue", L"xp-blue", 3, 1, 0, 0, 40, 1,
      RGB(0x24,0x5E,0xD6), RGB(0x24,0x5E,0xD6), RGB(0x24,0x5E,0xD6), RGB(0x3A,0x7B,0xD5), RGB(0x7F,0xB2,0xE5),
      false, false, L"Tahoma", 0, 4, 2, -1, 0, false, false, false, false, 0 },
    { L"Windows XP - Luna Olive", L"xp-olive", 3, 3, 0, 0, 40, 1,
      RGB(0x6E,0x8B,0x3D), RGB(0x6E,0x8B,0x3D), RGB(0x6E,0x8B,0x3D), RGB(0x7A,0x9A,0x52), RGB(0xB5,0xC7,0x8E),
      false, false, L"Tahoma", 0, 4, 2, -1, 0, false, false, false, false, 0 },
    { L"Windows XP - Luna Silver", L"xp-silver", 3, 2, 0, 0, 40, 1,
      RGB(0x9F,0xB0,0xC0), RGB(0x9F,0xB0,0xC0), RGB(0x5A,0x6E,0x82), RGB(0x8E,0x99,0xA5), RGB(0xC3,0xC9,0xCF),
      false, false, L"Tahoma", 0, 4, 2, -1, 0, false, false, false, false, 0 },
    { L"Windows Vista - Aero", L"vista", 4, 5, 0, 0, 40, 0,
      RGB(0x2A,0x2E,0x34), RGB(0x22,0x26,0x2C), RGB(0x4A,0x90,0xD9), RGB(0x1B,0x3A,0x4B), RGB(0x2E,0x6E,0x8E),
      true, true, L"Segoe UI", 0, 2, 2, -1, 0, false, false, false, false, 0 },
    { L"Windows 7 - Aero", L"win7", 2, 6, 0, 0, 40, 1,
      RGB(0x8E,0xB8,0xD8), RGB(0xD6,0xE4,0xF0), RGB(0x2E,0x74,0xB5), RGB(0x2E,0x74,0xB5), RGB(0x9E,0xC8,0xE8),
      true, true, L"Segoe UI", 0, 2, 2, -1, 0, false, false, false, false, 0 },
    { L"macOS - Light", L"macos-light", 0, 0, 0, 1, 28, 1,
      RGB(0xF2,0xF2,0xF2), RGB(0xF2,0xF2,0xF2), RGB(0x0A,0x84,0xFF), RGB(0x5E,0x8C,0xC8), RGB(0xB8,0xD4,0xF0),
      true, true, L"Segoe UI Variable", 2, 3, 3, 1, 0, true, false, false, false, 0 },
    { L"macOS - Dark", L"macos-dark", 0, 0, 0, 1, 28, 0,
      RGB(0x2C,0x2C,0x2E), RGB(0x2C,0x2C,0x2E), RGB(0x0A,0x84,0xFF), RGB(0x1C,0x2B,0x4A), RGB(0x3A,0x2B,0x5E),
      true, true, L"Segoe UI Variable", 2, 3, 3, 1, 0, true, false, false, false, 0 },
    { L"Windows 11", L"win11", 5, 4, 1, 0, 48, 0,
      RGB(0x20,0x20,0x20), RGB(0x2B,0x2B,0x2B), RGB(0x4C,0xC2,0xFF), RGB(0x16,0x2A,0x54), RGB(0x0B,0x14,0x2B),
      true, true, L"Segoe UI Variable", 0, 0, 0, -1, 0, false, false, false, false, 0 },
    { L"Tesla Open Deck (Dark)", L"tesla-deck", 5, 4, 1, 0, 48, 0,
      RGB(0x10,0x13,0x1B), RGB(0x14,0x18,0x22), RGB(0x3E,0x6A,0xE1), RGB(0x09,0x0C,0x12), RGB(0x16,0x1F,0x30),
      true, true, L"Segoe UI Variable", 2, 0, 0, -1, 0, false, true, false, false, 0 },
    { L"Tesla Open Deck (Light)", L"tesla-light", 5, 4, 1, 0, 48, 1,
      RGB(0xF4,0xF6,0xFA), RGB(0xF8,0xF9,0xFB), RGB(0x3E,0x6A,0xE1), RGB(0xE2,0xE8,0xF2), RGB(0xF5,0xF7,0xFB),
      true, true, L"Segoe UI Variable", 2, 0, 0, -1, 0, false, true, false, false, 0 },
    { L"Windows 8 - Metro", L"win8", 1, 0, 0, 0, 40, 0,
      RGB(0x09,0x28,0x42), RGB(0x0B,0x3D,0x5C), RGB(0x00,0xA4,0xEF), RGB(0x0A,0x3A,0x5E), RGB(0x04,0x18,0x2C),
      false, false, L"Segoe UI", 0, 0, 0, -1, 0, false, false, true, false, 0 },
    { L"Muelle Dock (Dark)", L"muelle-dark", 5, 4, 1, 0, 44, 0,
      RGB(0x14,0x18,0x22), RGB(0x1C,0x20,0x2B), RGB(0x8B,0x5C,0xF6), RGB(0x0D,0x14,0x26), RGB(0x1E,0x24,0x44),
      true, true, L"Segoe UI Variable", 2, 0, 0, -1, 0, false, false, false, true, 1 },
    { L"Muelle Dock (Light)", L"muelle-light", 5, 4, 1, 0, 44, 1,
      RGB(0xF2,0xF5,0xFA), RGB(0xF8,0xFA,0xFC), RGB(0x3B,0x82,0xF6), RGB(0xB8,0xD8,0xF8), RGB(0xE8,0xEE,0xFA),
      true, true, L"Segoe UI Variable", 2, 0, 0, -1, 0, false, false, false, true, 2 },
};
static int ThemeCount() { return (int)(sizeof(g_eraThemes) / sizeof(g_eraThemes[0])); }
static const wchar_t* ThemeName(int i) { return (i >= 0 && i < ThemeCount()) ? g_eraThemes[i].name : L""; }
static int ThemeIdByKey(const std::wstring& keyIn) {
    std::wstring k = Lower(Trim(keyIn));
    for (int i = 0; i < ThemeCount(); ++i) if (k == Lower(g_eraThemes[i].key)) return i;
    for (int i = 0; i < ThemeCount(); ++i) if (Lower(g_eraThemes[i].name).find(k) != std::wstring::npos && !k.empty()) return i;
    return -1;
}

// The layout snapshot taken when leaving the default theme, so switching back
// restores bar position/height/centre/skin/ui-mode/wallpaper/tesla-deck/metro/muelle exactly.
struct ThemeLayoutSnap {
    int uiMode, skin, center, barTop, barH, themeMode, barScheme, menuScheme, menuMode;
    COLORREF barCustom, menuCustom, accent;
    bool barAero, menuAero, accentFollow;
    int wallKind; COLORREF wallColor, wallGradA, wallGradB; int wallGradDir;
    int dockStyle, dockEdge; bool dockMag, dockOn;
    bool teslaDeck, metroDesk, muelleDock; int muelleTheme;
};
static ThemeLayoutSnap ThemeSnapLayout() {
    ThemeLayoutSnap s;
    s.uiMode = UIMode(); s.skin = g_barSkin; s.center = g_barCenter ? 1 : 0;
    s.barTop = g_barTop ? 1 : 0; s.barH = g_barH; s.themeMode = g_themeMode;
    s.barScheme = g_barScheme; s.menuScheme = g_menuScheme; s.menuMode = g_menuMode;
    s.barCustom = g_barCustom; s.menuCustom = g_menuCustom;
    s.accent = RegGetDword(L"Accent", 0xFFFFFFFF);
    s.barAero = g_barAero; s.menuAero = g_menuAero; s.accentFollow = g_accentFollow;
    s.wallKind = g_wallKind; s.wallColor = g_wallColor;
    s.wallGradA = g_wallGradA; s.wallGradB = g_wallGradB; s.wallGradDir = g_wallGradDir;
    s.dockStyle = DockGetStyle(); s.dockEdge = DockGetEdge();
    s.dockMag = DockGetMag(); s.dockOn = DockAnyOnFwd();
    s.teslaDeck = g_teslaDesk; s.metroDesk = g_metroDesk;
    s.muelleDock = g_muelleOn; s.muelleTheme = g_muelleTheme;
    return s;
}
static std::wstring ThemeSnapSerialize(const ThemeLayoutSnap& s) {
    wchar_t buf[512];
    swprintf_s(buf, L"%d,%d,%d,%d,%d,%d,%d,%d,%d,%lu,%lu,%lu,%d,%d,%d,%d,%lu,%lu,%lu,%d,%d,%d,%d,%d,%d,%d,%d,%d",
               s.uiMode, s.skin, s.center, s.barTop, s.barH, s.themeMode, s.barScheme, s.menuScheme, s.menuMode,
               (unsigned long)s.barCustom, (unsigned long)s.menuCustom, (unsigned long)s.accent,
               s.barAero ? 1 : 0, s.menuAero ? 1 : 0, s.accentFollow ? 1 : 0,
               s.wallKind, (unsigned long)s.wallColor, (unsigned long)s.wallGradA, (unsigned long)s.wallGradB,
               s.wallGradDir, s.dockStyle, s.dockEdge, s.dockMag ? 1 : 0, s.dockOn ? 1 : 0,
               s.teslaDeck ? 1 : 0, s.metroDesk ? 1 : 0, s.muelleDock ? 1 : 0, s.muelleTheme);
    return buf;
}
static bool ThemeSnapParse(const std::wstring& str, ThemeLayoutSnap& s) {
    unsigned long bc = 0, mc = 0, ac = 0, wc = 0, wa = 0, wb = 0;
    int ba = 0, ma = 0, af = 0, dm = 0, don = 0, td = 0, md = 0, mu = 0, mt = 0;
    int n = swscanf_s(str.c_str(), L"%d,%d,%d,%d,%d,%d,%d,%d,%d,%lu,%lu,%lu,%d,%d,%d,%d,%lu,%lu,%lu,%d,%d,%d,%d,%d,%d,%d,%d,%d",
                      &s.uiMode, &s.skin, &s.center, &s.barTop, &s.barH, &s.themeMode, &s.barScheme,
                      &s.menuScheme, &s.menuMode, &bc, &mc, &ac, &ba, &ma, &af,
                      &s.wallKind, &wc, &wa, &wb, &s.wallGradDir, &s.dockStyle, &s.dockEdge, &dm, &don, &td, &md, &mu, &mt);
    if (n < 24) return false;
    s.barCustom = (COLORREF)bc; s.menuCustom = (COLORREF)mc; s.accent = (COLORREF)ac;
    s.barAero = ba != 0; s.menuAero = ma != 0; s.accentFollow = af != 0;
    s.wallColor = (COLORREF)wc; s.wallGradA = (COLORREF)wa; s.wallGradB = (COLORREF)wb;
    s.dockMag = dm != 0; s.dockOn = don != 0;
    s.teslaDeck = (n >= 25) ? (td != 0) : false;
    s.metroDesk = (n >= 26) ? (md != 0) : false;
    s.muelleDock = (n >= 27) ? (mu != 0) : false;
    s.muelleTheme = (n >= 28) ? mt : 0;
    return true;
}

// Apply one era theme atomically: every knob is set first, then a single
// RefreshTheme + ApplyBarSettings repaint presents the finished state (the
// 4.78.1 present-skip still applies to the ticks after the switch).
static void ThemeApply(int id, bool persist) {
    if (id < 0 || id >= ThemeCount()) id = 0;
    if (id != 0 && g_themeId == 0 && persist) {
        // leaving the default theme: remember the exact layout to come back to
        RegSetStr(L"ThemeSavedLayout", ThemeSnapSerialize(ThemeSnapLayout()));
    }
    g_themeId = id;
    if (persist) RegSetDword(L"ThemeId", (DWORD)id);
    if (id == 0) {
        ThemeLayoutSnap s;
        if (ThemeSnapParse(RegGetStr(L"ThemeSavedLayout"), s)) {
            SetUIMode(s.uiMode);
            g_barCustom = s.barCustom; RegSetDword(L"BarCustom", (DWORD)s.barCustom);
            g_menuCustom = s.menuCustom; RegSetDword(L"MenuCustom", (DWORD)s.menuCustom);
            SetBarScheme(s.barScheme);
            if (s.menuMode == 2) { MenuTakeOwn(); SetMenuScheme(s.menuScheme); }
            g_themeMode = s.themeMode; RegSetDword(L"ThemeMode", (DWORD)s.themeMode);
            SetBarSkin(s.skin); SetBarCenter(s.center != 0);
            g_barTop = s.barTop != 0; RegSetDword(L"BarTop", g_barTop ? 1 : 0);
            SetBarAero(s.barAero); SetMenuAero(s.menuAero);
            g_accentFollow = s.accentFollow; RegSetDword(L"AccentFollow", g_accentFollow ? 1 : 0);
            if (s.accent == 0xFFFFFFFF) RegDeleteValueNamed(L"Accent");
            else RegSetDword(L"Accent", (DWORD)s.accent);
            g_wallKind = s.wallKind; g_wallColor = s.wallColor;
            g_wallGradA = s.wallGradA; g_wallGradB = s.wallGradB; g_wallGradDir = s.wallGradDir;
            WallKindSave(); FreeWallCache();
            DockSetStyle(s.dockStyle); DockSetEdge(s.dockEdge); DockSetMag(s.dockMag);
            DockShow(s.dockOn);
            g_metroDesk = s.metroDesk; if (persist) RegSetDword(L"MetroDesk", g_metroDesk ? 1 : 0);
            TeslaDeckSet(s.teslaDeck, persist);
            g_muelleTheme = s.muelleTheme; if (persist) RegSetDword(L"MuelleTheme", (DWORD)g_muelleTheme);
            MuelleApply(s.muelleDock, persist);
            g_themeFont = L"Segoe UI"; g_themeLabelStyle = 0; g_themeStartStyle = 0; g_themeBtnStyle = 0;
            SetBarHeight(s.barH, true);
            ApplyBarSettings(); RefreshTheme();
            if (g_desktop) InvalidateRect(g_desktop, nullptr, FALSE);
            return;
        }
        // no snapshot (fresh install): fall through to the default row below
    }
    const EraTheme& t = g_eraThemes[id];
    SetUIMode(t.uiMode);
    g_barCustom = t.barCustom; RegSetDword(L"BarCustom", (DWORD)t.barCustom);
    g_menuCustom = t.menuCustom; RegSetDword(L"MenuCustom", (DWORD)t.menuCustom);
    SetBarScheme(9); MenuTakeOwn(); SetMenuScheme(9);
    g_themeMode = t.themeMode; RegSetDword(L"ThemeMode", (DWORD)t.themeMode);
    SetBarSkin(t.skin); SetBarCenter(t.center != 0);
    g_barTop = t.barTop != 0; RegSetDword(L"BarTop", g_barTop ? 1 : 0);
    SetBarAero(t.barAero); SetMenuAero(t.menuAero);
    // accent: per-theme saved accent wins, then the global override, then the era accent
    DWORD perTheme = RegGetDword((L"ThemeAccent" + std::to_wstring(id)).c_str(), 0xFFFFFFFF);
    DWORD override_ = RegGetDword(L"ThemeAccentOverride", 0xFFFFFFFF);
    COLORREF accent = perTheme != 0xFFFFFFFF ? (COLORREF)(perTheme & 0xFFFFFF)
                    : override_ != 0xFFFFFFFF ? (COLORREF)(override_ & 0xFFFFFF) : t.accent;
    g_accentFollow = false; RegSetDword(L"AccentFollow", 0);
    RegSetDword(L"Accent", (DWORD)accent);
    // wallpaper suggestion: era gradient (solid for classic teal)
    g_wallKind = 2; g_wallGradA = t.wallA; g_wallGradB = t.wallB; g_wallGradDir = 2;
    WallKindSave(); FreeWallCache();
    g_themeFont = t.font; g_themeLabelStyle = t.labelStyle;
    g_themeStartStyle = t.startStyle; g_themeBtnStyle = t.btnStyle;
    if (t.dockStyle >= 0) {
        DockSetStyle(t.dockStyle); DockSetEdge(t.dockEdge); DockSetMag(t.dockMag);
        DockShow(true);
    }
    g_metroDesk = t.metroDesk; if (persist) RegSetDword(L"MetroDesk", g_metroDesk ? 1 : 0);
    TeslaDeckSet(t.teslaDeck, persist);
    if (t.muelleDock) {
        g_muelleTheme = t.muelleTheme;
        if (persist) RegSetDword(L"MuelleTheme", (DWORD)g_muelleTheme);
        MuelleApply(true, persist);
    } else if (g_muelleOn) {
        MuelleApply(false, persist);
    }
    SetBarHeight(t.barH, true);
    ApplyBarSettings(); RefreshTheme();
    if (g_desktop) InvalidateRect(g_desktop, nullptr, FALSE);
    if (persist && RegGetDword(L"ThemeSound", 0)) MessageBeep(MB_OK);   // system sound only
}
static void ThemeLoad() {
    int id = (int)RegGetDword(L"ThemeId", 0);
    if (id < 0 || id >= ThemeCount()) id = 0;
    g_themeId = id;
    if (id != 0) {
        const EraTheme& t = g_eraThemes[id];
        g_themeFont = t.font; g_themeLabelStyle = t.labelStyle;
        g_themeStartStyle = t.startStyle; g_themeBtnStyle = t.btnStyle;
    }
}

// ---- import/export: documented plain-text format (key=value, # comments) ----
//   # StarDesktop theme
//   theme=win95            (era key, see :theme list)
//   accent=000080          (optional RRGGBB custom accent on top)
//   sound=1                (optional classic sound-scheme toggle)
//   barheight=32           (optional metric override after applying)
static std::wstring ThemeExportText() {
    const EraTheme& t = g_eraThemes[g_themeId];
    wchar_t buf[256];
    swprintf_s(buf, L"# StarDesktop theme\r\ntheme=%ls\r\naccent=%06lX\r\nsound=%lu\r\nbarheight=%d\r\n",
               t.key, (unsigned long)(RegGetDword(L"Accent", (DWORD)t.accent) & 0xFFFFFF),
               (unsigned long)RegGetDword(L"ThemeSound", 0), g_barH);
    return buf;
}
static bool ThemeImportText(const std::wstring& text, std::wstring& err) {
    int id = -1; long accent = -1; int sound = -1, barH = -1;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t eol = text.find(L'\n', pos);
        std::wstring raw = text.substr(pos, eol == std::wstring::npos ? std::wstring::npos : eol - pos);
        while (!raw.empty() && (raw.back() == L'\r' || raw.back() == L' ' || raw.back() == L'\t')) raw.pop_back();
        std::wstring line = Trim(raw);
        pos = eol == std::wstring::npos ? text.size() + 1 : eol + 1;
        if (line.empty() || line[0] == L'#') continue;
        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) { err = L"bad line: " + line; return false; }
        std::wstring k = Lower(Trim(line.substr(0, eq))), v = Trim(line.substr(eq + 1));
        if (k == L"theme") { id = ThemeIdByKey(v); if (id < 0) { err = L"unknown theme: " + v; return false; } }
        else if (k == L"accent") accent = wcstol(v.c_str(), nullptr, 16);
        else if (k == L"sound") sound = _wtoi(v.c_str()) ? 1 : 0;
        else if (k == L"barheight") barH = _wtoi(v.c_str());
        else { err = L"unknown key: " + k; return false; }
    }
    if (id < 0) { err = L"no theme= line"; return false; }
    if (accent >= 0) RegSetDword((L"ThemeAccent" + std::to_wstring(id)).c_str(), (DWORD)accent);
    if (sound >= 0) RegSetDword(L"ThemeSound", (DWORD)sound);
    ThemeApply(id);
    if (barH > 0) { SetBarHeight(barH, true); ApplyBarSettings(); }
    return true;
}
