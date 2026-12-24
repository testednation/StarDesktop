#pragma once
// ---- 4.84.0: Tesla Open Deck style desktop dashboard (pure Win32 + GDI+) ----
// Clean-room EV cockpit + Open Deck interactive desktop style for StarDesktop.
// Zero external DLLs, zero image assets, zero PUA font dependencies (all UI icons
// are crisp procedural GDI+ vectors so they render identically on Win11, Win10,
// Win7, Windows XP SP3, WinPE, and Wine).
//
// Settable as a desktop style from:
//   - Right-click Desktop -> Desktop style -> Tesla Open Deck Dashboard
//   - Right-click Desktop / Taskbar -> Personalize -> Era theme -> Tesla Open Deck (Dark / Light)
//   - Settings -> Desktop -> Tesla Open Deck dashboard (Registry: TeslaDeck DWORD 0/1)
//   - Settings -> General -> Era theme (Tesla Open Deck Dark / Light)
//   - Launcher commands: :tesla [on|off|toggle|dark|light|overview|apps|controls], :opendeck, :deck, :theme tesla-deck

enum TeslaHitKind {
    TD_NONE = 0,
    TD_SEARCH,
    TD_TAB,
    TD_THEME_TOGGLE,
    TD_VD,
    TD_QUICK_TOGGLE,
    TD_MEDIA,
    TD_WEATHER,
    TD_DRIVE,
    TD_ACTION,
    TD_APP,
    TD_PIN,
    TD_PAGE,
    TD_VOL,
    TD_BRIGHT,
    TD_DOCK_CMD,
    TD_DESK_MENU
};

enum TeslaIconId {
    TI_SEARCH = 0,
    TI_MOON,
    TI_DND,
    TI_SETTINGS,
    TI_SLIDERS,
    TI_LOCK,
    TI_FOLDER,
    TI_TERMINAL,
    TI_GRID,
    TI_MISSION,
    TI_PULSE,
    TI_WIDGETS,
    TI_ZONES,
    TI_DESKTOP,
    TI_MUSIC,
    TI_PREV,
    TI_PLAY,
    TI_PAUSE,
    TI_NEXT,
    TI_SPEAKER,
    TI_MUTE,
    TI_POWER,
    TI_APP
};

struct TeslaHit {
    int kind;
    int arg;
    RECT rc;
    std::wstring tip;
};

static std::vector<TeslaHit> g_teslaHits;
static int g_teslaHot = -1;
static int g_teslaLastW = 0, g_teslaLastH = 0;

struct TeslaPalette {
    bool light;
    Color scrim;          // atmospheric backdrop tint over wallpaper
    Color leftBg;         // left telemetry cockpit card
    Color rightBg;        // right open-deck backdrop
    Color cardBg;         // inner widget/pad surface
    Color cardHover;      // hovered pad surface
    Color cardActive;     // active toggle surface
    Color dockBg;         // bottom floating Tesla dock
    Color border;         // crisp 1px hairline border
    Color borderHi;       // highlighted border
    Color accent;         // Tesla electric blue (or custom theme accent)
    Color autopilot;      // iconic Tesla electric blue/cyan for FSD lane beam
    Color crimson;        // Tesla red highlight
    Color emerald;        // EV battery / regen green
    Color amber;          // medium-high load
    COLORREF text;        // primary text
    COLORREF muted;       // secondary text
    COLORREF dim;         // subtle label text
    Color laneLine;       // perspective road lane stroke
    Color carBodyA;       // EV silhouette gradient top
    Color carBodyB;       // EV silhouette gradient bottom
    Color carGlass;       // EV canopy glass
};

static TeslaPalette TeslaMakePalette() {
    bool light = ShellIsLight();
    TeslaPalette p = {};
    p.light = light;
    // Use Tesla electric blue as the signature Open Deck accent unless the user
    // chose a non-default custom accent color.
    COLORREF ac = C_ACCENT;
    if (ac == RGB(0xFF, 0x8C, 0x00) || g_themeId == 11 || g_themeId == 12)
        ac = RGB(0x3E, 0x6A, 0xE1);
    p.accent    = Color(255, GetRValue(ac), GetGValue(ac), GetBValue(ac));
    p.autopilot = Color(255, 0x3B, 0x82, 0xF6);
    p.crimson   = Color(255, 0xE8, 0x21, 0x27);
    p.emerald   = Color(255, 0x22, 0xC5, 0x5E);
    p.amber     = Color(255, 0xF5, 0x9E, 0x0B);

    if (light) {
        p.scrim      = Color(148, 0xEC, 0xF0, 0xF5);
        p.leftBg     = Color(240, 0xF7, 0xF8, 0xFA);
        p.rightBg    = Color(220, 0xEE, 0xF1, 0xF6);
        p.cardBg     = Color(246, 0xFF, 0xFF, 0xFF);
        p.cardHover  = Color(250, 0xE6, 0xED, 0xFA);
        p.cardActive = Color(235, GetRValue(ac), GetGValue(ac), GetBValue(ac));
        p.dockBg     = Color(245, 0xF8, 0xF9, 0xFB);
        p.border     = Color(34,  0x17, 0x1A, 0x20);
        p.borderHi   = Color(145, GetRValue(ac), GetGValue(ac), GetBValue(ac));
        p.text       = RGB(0x17, 0x1A, 0x20);
        p.muted      = RGB(0x5A, 0x63, 0x72);
        p.dim        = RGB(0x84, 0x8D, 0x9B);
        p.laneLine   = Color(64,  0x5C, 0x68, 0x7A);
        p.carBodyA   = Color(255, 0xFF, 0xFF, 0xFF);
        p.carBodyB   = Color(255, 0xC4, 0xCE, 0xDC);
        p.carGlass   = Color(238, 0x1E, 0x26, 0x34);
    } else {
        p.scrim      = Color(164, 0x07, 0x09, 0x0E);
        p.leftBg     = Color(240, 0x11, 0x14, 0x1C);
        p.rightBg    = Color(216, 0x0C, 0x0F, 0x16);
        p.cardBg     = Color(232, 0x17, 0x1C, 0x26);
        p.cardHover  = Color(244, 0x21, 0x28, 0x38);
        p.cardActive = Color(235, GetRValue(ac), GetGValue(ac), GetBValue(ac));
        p.dockBg     = Color(244, 0x10, 0x13, 0x1B);
        p.border     = Color(34,  0xFF, 0xFF, 0xFF);
        p.borderHi   = Color(165, GetRValue(ac), GetGValue(ac), GetBValue(ac));
        p.text       = RGB(0xF4, 0xF6, 0xFA);
        p.muted      = RGB(0x9A, 0xA4, 0xB5);
        p.dim        = RGB(0x66, 0x70, 0x82);
        p.laneLine   = Color(78,  0x7A, 0x96, 0xC4);
        p.carBodyA   = Color(255, 0xE6, 0xEC, 0xF5);
        p.carBodyB   = Color(255, 0x8A, 0x96, 0xAA);
        p.carGlass   = Color(245, 0x0D, 0x12, 0x1C);
    }
    return p;
}

static void TeslaAddHit(int kind, int arg, RECT rc, const std::wstring& tip = L"") {
    TeslaHit h; h.kind = kind; h.arg = arg; h.rc = rc; h.tip = tip;
    g_teslaHits.push_back(std::move(h));
}

static bool TeslaIsHot(int kind, int arg) {
    if (g_teslaHot < 0 || g_teslaHot >= (int)g_teslaHits.size()) return false;
    return g_teslaHits[(size_t)g_teslaHot].kind == kind && g_teslaHits[(size_t)g_teslaHot].arg == arg;
}

static void TeslaFillRound(Graphics& g, REAL x, REAL y, REAL w, REAL h, REAL r, Color fill, Color border, REAL bw = 1.f) {
    if (w < 2.f || h < 2.f) return;
    REAL rad = r;
    if (rad > w * 0.5f) rad = w * 0.5f;
    if (rad > h * 0.5f) rad = h * 0.5f;
    GraphicsPath path;
    RoundRectPath(path, x, y, w, h, rad);
    SolidBrush sb(fill);
    g.FillPath(&sb, &path);
    if (border.GetA() > 0 && bw > 0.f) {
        Pen pen(border, bw);
        g.DrawPath(&pen, &path);
    }
}

// Pure procedural GDI+ vector icon library (works on every Windows version, WinPE, XP, and Wine)
static void TeslaDrawVectorIcon(Graphics& g, int iconId, COLORREF col, RectF r, REAL sz) {
    REAL cx = r.X + r.Width * 0.5f;
    REAL cy = r.Y + r.Height * 0.5f;
    REAL s = sz * 0.5f;
    REAL sw = sz >= 16.f ? 1.8f : 1.5f;
    Color c(255, GetRValue(col), GetGValue(col), GetBValue(col));
    Pen pen(c, sw);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    SolidBrush br(c);

    switch (iconId) {
    case TI_SEARCH: {
        REAL rad = s * 0.62f;
        g.DrawEllipse(&pen, cx - s * 0.80f, cy - s * 0.80f, rad * 2.f, rad * 2.f);
        g.DrawLine(&pen, cx + s * 0.25f, cy + s * 0.25f, cx + s * 0.82f, cy + s * 0.82f);
        break;
    }
    case TI_MOON: {
        GraphicsPath p;
        p.AddArc(cx - s * 0.72f, cy - s * 0.72f, s * 1.44f, s * 1.44f, 40.f, 250.f);
        g.DrawPath(&pen, &p);
        g.DrawArc(&pen, cx - s * 0.28f, cy - s * 0.68f, s * 1.10f, s * 1.10f, 115.f, 165.f);
        break;
    }
    case TI_DND: {
        g.DrawEllipse(&pen, cx - s * 0.75f, cy - s * 0.75f, s * 1.50f, s * 1.50f);
        g.DrawLine(&pen, cx - s * 0.42f, cy, cx + s * 0.42f, cy);
        break;
    }
    case TI_SETTINGS: {
        g.DrawEllipse(&pen, cx - s * 0.36f, cy - s * 0.36f, s * 0.72f, s * 0.72f);
        for (int k = 0; k < 6; ++k) {
            REAL ang = (REAL)k * 3.14159265f / 3.f;
            REAL cs = (REAL)cos(ang), sn = (REAL)sin(ang);
            g.DrawLine(&pen, cx + cs * s * 0.50f, cy + sn * s * 0.50f, cx + cs * s * 0.82f, cy + sn * s * 0.82f);
        }
        break;
    }
    case TI_SLIDERS: {
        REAL y1 = cy - s * 0.45f, y2 = cy + s * 0.45f;
        g.DrawLine(&pen, cx - s * 0.80f, y1, cx + s * 0.80f, y1);
        g.DrawLine(&pen, cx - s * 0.80f, y2, cx + s * 0.80f, y2);
        g.FillEllipse(&br, cx + s * 0.12f, y1 - s * 0.24f, s * 0.48f, s * 0.48f);
        g.FillEllipse(&br, cx - s * 0.60f, y2 - s * 0.24f, s * 0.48f, s * 0.48f);
        break;
    }
    case TI_LOCK: {
        g.DrawArc(&pen, cx - s * 0.42f, cy - s * 0.82f, s * 0.84f, s * 0.82f, 180.f, 180.f);
        GraphicsPath bp;
        RoundRectPath(bp, cx - s * 0.64f, cy - s * 0.12f, s * 1.28f, s * 0.94f, s * 0.22f);
        g.DrawPath(&pen, &bp);
        g.FillEllipse(&br, cx - s * 0.14f, cy + s * 0.22f, s * 0.28f, s * 0.28f);
        break;
    }
    case TI_FOLDER: {
        PointF pts[6] = {
            PointF(cx - s * 0.82f, cy - s * 0.58f),
            PointF(cx - s * 0.22f, cy - s * 0.58f),
            PointF(cx - s * 0.04f, cy - s * 0.34f),
            PointF(cx + s * 0.82f, cy - s * 0.34f),
            PointF(cx + s * 0.82f, cy + s * 0.62f),
            PointF(cx - s * 0.82f, cy + s * 0.62f),
        };
        g.DrawPolygon(&pen, pts, 6);
        break;
    }
    case TI_TERMINAL: {
        GraphicsPath bp;
        RoundRectPath(bp, cx - s * 0.82f, cy - s * 0.64f, s * 1.64f, s * 1.28f, s * 0.24f);
        g.DrawPath(&pen, &bp);
        g.DrawLine(&pen, cx - s * 0.45f, cy - s * 0.24f, cx - s * 0.12f, cy);
        g.DrawLine(&pen, cx - s * 0.12f, cy, cx - s * 0.45f, cy + s * 0.24f);
        g.DrawLine(&pen, cx + s * 0.04f, cy + s * 0.26f, cx + s * 0.46f, cy + s * 0.26f);
        break;
    }
    case TI_GRID: {
        REAL d = s * 0.36f, step = s * 0.56f;
        for (int r0 = -1; r0 <= 1; ++r0)
            for (int c0 = -1; c0 <= 1; ++c0)
                g.FillEllipse(&br, cx + c0 * step - d * 0.5f, cy + r0 * step - d * 0.5f, d, d);
        break;
    }
    case TI_MISSION: {
        GraphicsPath a, b;
        RoundRectPath(a, cx - s * 0.80f, cy - s * 0.66f, s * 0.72f, s * 0.62f, s * 0.16f);
        RoundRectPath(b, cx + s * 0.08f, cy - s * 0.66f, s * 0.72f, s * 0.62f, s * 0.16f);
        g.DrawPath(&pen, &a); g.DrawPath(&pen, &b);
        GraphicsPath c0;
        RoundRectPath(c0, cx - s * 0.42f, cy + s * 0.12f, s * 0.84f, s * 0.56f, s * 0.16f);
        g.DrawPath(&pen, &c0);
        break;
    }
    case TI_PULSE: {
        PointF pts[6] = {
            PointF(cx - s * 0.84f, cy + s * 0.10f),
            PointF(cx - s * 0.40f, cy + s * 0.10f),
            PointF(cx - s * 0.18f, cy - s * 0.66f),
            PointF(cx + s * 0.14f, cy + s * 0.66f),
            PointF(cx + s * 0.38f, cy - s * 0.14f),
            PointF(cx + s * 0.84f, cy - s * 0.14f),
        };
        g.DrawLines(&pen, pts, 6);
        break;
    }
    case TI_WIDGETS: {
        GraphicsPath a, b, c0;
        RoundRectPath(a, cx - s * 0.80f, cy - s * 0.70f, s * 0.70f, s * 1.40f, s * 0.18f);
        RoundRectPath(b, cx + s * 0.08f, cy - s * 0.70f, s * 0.72f, s * 0.62f, s * 0.18f);
        RoundRectPath(c0, cx + s * 0.08f, cy + s * 0.08f, s * 0.72f, s * 0.62f, s * 0.18f);
        g.DrawPath(&pen, &a); g.DrawPath(&pen, &b); g.DrawPath(&pen, &c0);
        break;
    }
    case TI_ZONES: {
        GraphicsPath o;
        RoundRectPath(o, cx - s * 0.80f, cy - s * 0.64f, s * 1.60f, s * 1.28f, s * 0.20f);
        g.DrawPath(&pen, &o);
        g.DrawLine(&pen, cx - s * 0.06f, cy - s * 0.64f, cx - s * 0.06f, cy + s * 0.64f);
        g.DrawLine(&pen, cx - s * 0.06f, cy, cx + s * 0.80f, cy);
        break;
    }
    case TI_DESKTOP: {
        GraphicsPath m;
        RoundRectPath(m, cx - s * 0.82f, cy - s * 0.68f, s * 1.64f, s * 1.06f, s * 0.18f);
        g.DrawPath(&pen, &m);
        g.DrawLine(&pen, cx, cy + s * 0.38f, cx, cy + s * 0.72f);
        g.DrawLine(&pen, cx - s * 0.42f, cy + s * 0.72f, cx + s * 0.42f, cy + s * 0.72f);
        break;
    }
    case TI_MUSIC: {
        g.DrawLine(&pen, cx - s * 0.24f, cy + s * 0.44f, cx - s * 0.24f, cy - s * 0.60f);
        g.DrawLine(&pen, cx + s * 0.46f, cy + s * 0.30f, cx + s * 0.46f, cy - s * 0.72f);
        g.DrawLine(&pen, cx - s * 0.24f, cy - s * 0.60f, cx + s * 0.46f, cy - s * 0.72f);
        g.FillEllipse(&br, cx - s * 0.62f, cy + s * 0.26f, s * 0.44f, s * 0.36f);
        g.FillEllipse(&br, cx + s * 0.08f, cy + s * 0.14f, s * 0.44f, s * 0.36f);
        break;
    }
    case TI_PREV: {
        g.DrawLine(&pen, cx - s * 0.56f, cy - s * 0.56f, cx - s * 0.56f, cy + s * 0.56f);
        PointF tri[3] = {
            PointF(cx - s * 0.32f, cy),
            PointF(cx + s * 0.58f, cy - s * 0.56f),
            PointF(cx + s * 0.58f, cy + s * 0.56f)
        };
        g.FillPolygon(&br, tri, 3);
        break;
    }
    case TI_PLAY: {
        PointF tri[3] = {
            PointF(cx - s * 0.42f, cy - s * 0.60f),
            PointF(cx + s * 0.64f, cy),
            PointF(cx - s * 0.42f, cy + s * 0.60f)
        };
        g.FillPolygon(&br, tri, 3);
        break;
    }
    case TI_PAUSE: {
        g.FillRectangle(&br, cx - s * 0.48f, cy - s * 0.56f, s * 0.32f, s * 1.12f);
        g.FillRectangle(&br, cx + s * 0.16f, cy - s * 0.56f, s * 0.32f, s * 1.12f);
        break;
    }
    case TI_NEXT: {
        g.DrawLine(&pen, cx + s * 0.56f, cy - s * 0.56f, cx + s * 0.56f, cy + s * 0.56f);
        PointF tri[3] = {
            PointF(cx + s * 0.32f, cy),
            PointF(cx - s * 0.58f, cy - s * 0.56f),
            PointF(cx - s * 0.58f, cy + s * 0.56f)
        };
        g.FillPolygon(&br, tri, 3);
        break;
    }
    case TI_SPEAKER:
    case TI_MUTE: {
        PointF spk[6] = {
            PointF(cx - s * 0.74f, cy - s * 0.26f),
            PointF(cx - s * 0.34f, cy - s * 0.26f),
            PointF(cx + s * 0.10f, cy - s * 0.64f),
            PointF(cx + s * 0.10f, cy + s * 0.64f),
            PointF(cx - s * 0.34f, cy + s * 0.26f),
            PointF(cx - s * 0.74f, cy + s * 0.26f),
        };
        g.FillPolygon(&br, spk, 6);
        if (iconId == TI_SPEAKER) {
            g.DrawArc(&pen, cx + s * 0.06f, cy - s * 0.44f, s * 0.56f, s * 0.88f, -55.f, 110.f);
        } else {
            g.DrawLine(&pen, cx + s * 0.28f, cy - s * 0.32f, cx + s * 0.78f, cy + s * 0.32f);
            g.DrawLine(&pen, cx + s * 0.78f, cy - s * 0.32f, cx + s * 0.28f, cy + s * 0.32f);
        }
        break;
    }
    case TI_POWER: {
        g.DrawArc(&pen, cx - s * 0.68f, cy - s * 0.62f, s * 1.36f, s * 1.36f, -52.f, 284.f);
        g.DrawLine(&pen, cx, cy - s * 0.82f, cx, cy - s * 0.12f);
        break;
    }
    default: {
        GraphicsPath bp;
        RoundRectPath(bp, cx - s * 0.62f, cy - s * 0.62f, s * 1.24f, s * 1.24f, s * 0.28f);
        g.DrawPath(&pen, &bp);
        break;
    }
    }
}

// Procedural top-down Tesla EV silhouette + Autopilot-style perspective lane visualization
static void TeslaDrawVehicleCluster(Graphics& g, const TeslaPalette& pal, RECT rc, int cpuPct, int memPct) {
    int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
    if (cw < Sc(120) || ch < Sc(90)) return;

    // Subtle dark/light viewport floor gradient
    {
        GraphicsPath vp;
        RoundRectPath(vp, (REAL)rc.left, (REAL)rc.top, (REAL)cw, (REAL)ch, (REAL)Sc(14));
        Color topC = pal.light ? Color(224, 0xE6, 0xEC, 0xF5) : Color(236, 0x0A, 0x0D, 0x14);
        Color botC = pal.light ? Color(238, 0xD6, 0xDF, 0xEC) : Color(240, 0x13, 0x19, 0x26);
        LinearGradientBrush lg(Point(rc.left, rc.top), Point(rc.left, rc.bottom), topC, botC);
        g.FillPath(&lg, &vp);
        Pen bp(pal.border, 1.f);
        g.DrawPath(&bp, &vp);
    }

    // Top EV Power / Regen bar (mirrors Tesla's live kW output bar right under the status row)
    {
        int pbPad = Sc(14), pbY = rc.top + Sc(10), pbH = Sc(4);
        int pbW = cw - 2 * pbPad;
        if (pbW > 20) {
            TeslaFillRound(g, (REAL)(rc.left + pbPad), (REAL)pbY, (REAL)pbW, (REAL)pbH, (REAL)Sc(2),
                           pal.light ? Color(40, 0, 0, 0) : Color(42, 255, 255, 255), Color(0, 0, 0, 0), 0.f);
            int load = imax(0, imin(100, cpuPct));
            int fillW = imax(Sc(12), pbW * load / 100);
            Color barCol = load >= 80 ? pal.crimson : (load >= 55 ? pal.amber : (load <= 18 ? pal.emerald : pal.autopilot));
            TeslaFillRound(g, (REAL)(rc.left + pbPad), (REAL)pbY, (REAL)fillW, (REAL)pbH, (REAL)Sc(2),
                           barCol, Color(0, 0, 0, 0), 0.f);
        }
    }

    // Left side of cluster: Hero Tesla Speedometer-style CPU Load + RAM + Net telemetry
    int leftW = cw * 44 / 100;
    {
        wchar_t numBuf[16]; swprintf_s(numBuf, L"%d", imax(0, imin(100, cpuPct)));
        DrawTextC(g, numBuf, pal.text,
                  RectF((REAL)(rc.left + Sc(16)), (REAL)(rc.top + Sc(22)), (REAL)(leftW - Sc(14)), (REAL)Sc(54)),
                  36.f, true, StringAlignmentNear);
        DrawTextC(g, L"% CPU LOAD", pal.muted,
                  RectF((REAL)(rc.left + Sc(18)), (REAL)(rc.top + Sc(76)), (REAL)(leftW - Sc(14)), (REAL)Sc(16)),
                  7.8f, true, StringAlignmentNear);

        wchar_t ramBuf[32]; swprintf_s(ramBuf, L"RAM  %d%%", imax(0, imin(100, memPct)));
        DrawTextC(g, ramBuf, pal.text,
                  RectF((REAL)(rc.left + Sc(18)), (REAL)(rc.top + Sc(104)), (REAL)(leftW - Sc(16)), (REAL)Sc(18)),
                  9.f, true, StringAlignmentNear);

        // Mini RAM progress bar
        int barW = imax(Sc(48), leftW - Sc(26));
        int barY = rc.top + Sc(124);
        TeslaFillRound(g, (REAL)(rc.left + Sc(18)), (REAL)barY, (REAL)barW, (REAL)Sc(5), (REAL)Sc(3),
                       pal.light ? Color(36, 0, 0, 0) : Color(40, 255, 255, 255), Color(0, 0, 0, 0), 0.f);
        int rw = imax(Sc(8), barW * imax(0, imin(100, memPct)) / 100);
        TeslaFillRound(g, (REAL)(rc.left + Sc(18)), (REAL)barY, (REAL)rw, (REAL)Sc(5), (REAL)Sc(3),
                       memPct >= 85 ? pal.crimson : pal.autopilot, Color(0, 0, 0, 0), 0.f);

        // Network / Host readout
        std::wstring netLbl = g_netKind == 1 ? (g_wifi.ssid.empty() ? L"Wi-Fi Connected" : g_wifi.ssid)
                            : (g_netKind == 2 ? L"Ethernet" : L"Local Mode");
        DrawTextC(g, netLbl, pal.muted,
                  RectF((REAL)(rc.left + Sc(18)), (REAL)(rc.bottom - Sc(30)), (REAL)(leftW - Sc(14)), (REAL)Sc(18)),
                  8.2f, false, StringAlignmentNear);
    }

    // Right side of cluster: Procedural top-down Tesla EV silhouette + perspective Autopilot lanes
    int vx = rc.left + leftW;
    int vw = rc.right - vx - Sc(8);
    int vy = rc.top + Sc(20);
    int vh = ch - Sc(28);
    if (vw >= Sc(90) && vh >= Sc(70)) {
        REAL cx = (REAL)vx + (REAL)vw * 0.52f;
        REAL topY = (REAL)vy + (REAL)Sc(6);
        REAL botY = (REAL)(vy + vh - Sc(4));
        REAL spanTop = (REAL)vw * 0.14f;
        REAL spanBot = (REAL)vw * 0.44f;

        // Perspective Autopilot lane guides + signature Tesla electric blue trajectory beam
        {
            Pen lanePen(pal.laneLine, (REAL)Sc(2));
            lanePen.SetStartCap(LineCapRound);
            lanePen.SetEndCap(LineCapRound);
            g.DrawLine(&lanePen, cx - spanTop, topY, cx - spanBot, botY);
            g.DrawLine(&lanePen, cx + spanTop, topY, cx + spanBot, botY);

            Color beamTop(18, pal.autopilot.GetR(), pal.autopilot.GetG(), pal.autopilot.GetB());
            Color beamBot(125, pal.autopilot.GetR(), pal.autopilot.GetG(), pal.autopilot.GetB());
            PointF beamPts[4] = {
                PointF(cx - spanTop * 0.56f, topY + (REAL)Sc(6)),
                PointF(cx + spanTop * 0.56f, topY + (REAL)Sc(6)),
                PointF(cx + spanBot * 0.44f, botY),
                PointF(cx - spanBot * 0.44f, botY)
            };
            LinearGradientBrush beamBr(PointF(cx, topY), PointF(cx, botY), beamTop, beamBot);
            g.FillPolygon(&beamBr, beamPts, 4);
        }

        // EV car proportions (top-down sculpted sedan/fastback)
        REAL carH = (REAL)imin(vh - Sc(18), Sc(138));
        REAL carW = carH * 0.48f;
        if (carW > (REAL)vw * 0.52f) { carW = (REAL)vw * 0.52f; carH = carW / 0.48f; }
        REAL carX = cx - carW * 0.5f;
        REAL carY = (REAL)vy + ((REAL)vh - carH) * 0.54f;

        // Soft floor shadow / ambient glow
        {
            GraphicsPath sh;
            RoundRectPath(sh, carX - (REAL)Sc(6), carY + (REAL)Sc(4), carW + (REAL)Sc(12), carH + (REAL)Sc(5), carW * 0.46f);
            SolidBrush sb(pal.light ? Color(38, 0x10, 0x18, 0x28) : Color(108, 0x00, 0x00, 0x00));
            g.FillPath(&sb, &sh);
        }

        // Aerodynamic side mirrors
        {
            SolidBrush mb(pal.carBodyB);
            REAL my = carY + carH * 0.28f;
            REAL mw = carW * 0.14f, mh = carH * 0.06f;
            g.FillEllipse(&mb, carX - mw * 0.65f, my, mw, mh);
            g.FillEllipse(&mb, carX + carW - mw * 0.35f, my, mw, mh);
        }

        // Main EV body contour
        {
            GraphicsPath body;
            RoundRectPath(body, carX, carY, carW, carH, carW * 0.42f);
            LinearGradientBrush bgr(PointF(carX, carY), PointF(carX + carW, carY + carH), pal.carBodyA, pal.carBodyB);
            g.FillPath(&bgr, &body);
            Pen rim(pal.light ? Color(95, 0x40, 0x48, 0x56) : Color(130, 0xFF, 0xFF, 0xFF), 1.1f);
            g.DrawPath(&rim, &body);
        }

        // Panoramic glass canopy (windshield + glass roof + rear fastback)
        {
            REAL gx = carX + carW * 0.15f;
            REAL gw = carW * 0.70f;
            REAL gy = carY + carH * 0.21f;
            REAL gh = carH * 0.57f;
            GraphicsPath canopy;
            RoundRectPath(canopy, gx, gy, gw, gh, gw * 0.36f);
            SolidBrush gb(pal.carGlass);
            g.FillPath(&gb, &canopy);

            // Specular highlight strip on panoramic glass
            Pen gl(Color(72, 255, 255, 255), 1.0f);
            g.DrawLine(&gl, gx + gw * 0.22f, gy + gh * 0.18f, gx + gw * 0.78f, gy + gh * 0.18f);
        }

        // Sculpted hood crease lines
        {
            Pen hp(pal.light ? Color(48, 0x20, 0x28, 0x38) : Color(60, 255, 255, 255), 1.0f);
            g.DrawLine(&hp, carX + carW * 0.28f, carY + carH * 0.07f, carX + carW * 0.22f, carY + carH * 0.21f);
            g.DrawLine(&hp, carX + carW * 0.72f, carY + carH * 0.07f, carX + carW * 0.78f, carY + carH * 0.21f);
        }

        // Glowing LED headlights (top)
        {
            Pen hl(Color(240, 0xDC, 0xF2, 0xFF), (REAL)Sc(2));
            hl.SetStartCap(LineCapRound); hl.SetEndCap(LineCapRound);
            g.DrawLine(&hl, carX + carW * 0.14f, carY + carH * 0.045f, carX + carW * 0.34f, carY + carH * 0.025f);
            g.DrawLine(&hl, carX + carW * 0.66f, carY + carH * 0.025f, carX + carW * 0.86f, carY + carH * 0.045f);
        }

        // Signature crimson taillight bar (bottom)
        {
            Pen tl(pal.crimson, (REAL)Sc(2));
            tl.SetStartCap(LineCapRound); tl.SetEndCap(LineCapRound);
            g.DrawLine(&tl, carX + carW * 0.15f, carY + carH * 0.96f, carX + carW * 0.38f, carY + carH * 0.975f);
            g.DrawLine(&tl, carX + carW * 0.62f, carY + carH * 0.975f, carX + carW * 0.85f, carY + carH * 0.96f);
        }
    }
}

// Smooth dual sparkline (CPU + RAM history)
static void TeslaDrawSparkline(Graphics& g, const TeslaPalette& pal, RECT rc) {
    int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
    if (cw < Sc(60) || ch < Sc(36)) return;
    TeslaFillRound(g, (REAL)rc.left, (REAL)rc.top, (REAL)cw, (REAL)ch, (REAL)Sc(12), pal.cardBg, pal.border, 1.f);

    DrawTextC(g, L"LIVE TELEMETRY", pal.dim,
              RectF((REAL)(rc.left + Sc(12)), (REAL)(rc.top + Sc(8)), (REAL)Sc(110), (REAL)Sc(14)),
              7.2f, true, StringAlignmentNear);

    wchar_t leg[48]; swprintf_s(leg, L"CPU %d%%  \u00B7  RAM %d%%", g_cpuPct, g_memPct);
    DrawTextC(g, leg, pal.muted,
              RectF((REAL)(rc.left + Sc(118)), (REAL)(rc.top + Sc(8)), (REAL)(cw - Sc(130)), (REAL)Sc(14)),
              7.5f, false, StringAlignmentFar);

    int gx = rc.left + Sc(12), gy = rc.top + Sc(28);
    int gw = cw - Sc(24), gh = ch - Sc(38);
    if (gw < 20 || gh < 12) return;

    // Subtle horizontal grid lines
    Pen gridPen(pal.light ? Color(22, 0, 0, 0) : Color(22, 255, 255, 255), 1.f);
    g.DrawLine(&gridPen, gx, gy, gx + gw, gy);
    g.DrawLine(&gridPen, gx, gy + gh / 2, gx + gw, gy + gh / 2);
    g.DrawLine(&gridPen, gx, gy + gh, gx + gw, gy + gh);

    auto drawSeries = [&](const std::vector<int>& hist, Color col, bool fillArea) {
        if (hist.size() < 2) return;
        size_t n = hist.size();
        std::vector<PointF> pts;
        pts.reserve(n + 2);
        for (size_t i = 0; i < n; ++i) {
            REAL px = (REAL)gx + (REAL)gw * (REAL)i / (REAL)(n - 1);
            int val = imax(0, imin(100, hist[i]));
            REAL py = (REAL)(gy + gh) - (REAL)gh * ((REAL)val / 100.f);
            pts.push_back(PointF(px, py));
        }
        if (fillArea) {
            std::vector<PointF> area = pts;
            area.push_back(PointF((REAL)(gx + gw), (REAL)(gy + gh)));
            area.push_back(PointF((REAL)gx, (REAL)(gy + gh)));
            LinearGradientBrush ab(Point(gx, gy), Point(gx, gy + gh),
                                   Color(72, col.GetR(), col.GetG(), col.GetB()),
                                   Color(4, col.GetR(), col.GetG(), col.GetB()));
            g.FillPolygon(&ab, area.data(), (INT)area.size());
        }
        Pen lp(col, 1.8f);
        lp.SetLineJoin(LineJoinRound);
        g.DrawLines(&lp, pts.data(), (INT)pts.size());
    };

    drawSeries(g_memHist, pal.emerald, false);
    drawSeries(g_cpuHist, pal.autopilot, true);
}

static void TeslaDeckPaintEx(HDC mem, Graphics& g, int w, int h, bool useFullBounds) {
    g_teslaHits.clear();
    g_teslaLastW = w; g_teslaLastH = h;
    if (w < Sc(480) || h < Sc(320)) return;

    int wl = useFullBounds ? 0 : imax(0, imin(w, WorkLeft()));
    int wt = useFullBounds ? 0 : imax(0, imin(h, WorkTop()));
    int wr = useFullBounds ? w : imax(wl + 1, imin(w, WorkRight()));
    int wb = useFullBounds ? h : imax(wt + 1, imin(h, WorkBottom()));
    if (!useFullBounds && (w != g_scrW || h != g_scrH)) { wl = 0; wt = 0; wr = w; wb = h; }

    int aw = wr - wl, ah = wb - wt;
    if (aw < Sc(480) || ah < Sc(320)) return;

    TeslaPalette pal = TeslaMakePalette();
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

    // Atmospheric cockpit scrim so dashboard typography always reads crisp over any wallpaper
    {
        SolidBrush sb(pal.scrim);
        g.FillRectangle(&sb, wl, wt, aw, ah);
    }

    int pad = Sc(16);
    int gap = Sc(14);
    int dockH = Sc(56);
    int contentTop = wt + pad;
    int contentBot = wb - pad - dockH - Sc(10);
    int contentH = contentBot - contentTop;
    if (contentH < Sc(200)) return;

    // Split cockpit geometry: Left Telemetry Pane (~34%) + Right Open Deck Pane (~66%)
    int leftW = imax(Sc(310), imin(Sc(430), (aw - 2 * pad - gap) * 34 / 100));
    RECT leftRc  = { wl + pad, contentTop, wl + pad + leftW, contentBot };
    RECT rightRc = { leftRc.right + gap, contentTop, wr - pad, contentBot };
    int rightW = rightRc.right - rightRc.left;

    // =========================================================================
    // 1. LEFT PANE: TESLA TELEMETRY COCKPIT
    // =========================================================================
    TeslaFillRound(g, (REAL)leftRc.left, (REAL)leftRc.top, (REAL)leftW, (REAL)contentH, (REAL)Sc(18),
                   pal.leftBg, pal.border, 1.f);

    int lx = leftRc.left + Sc(14);
    int lw = leftW - Sc(28);
    int ly = leftRc.top + Sc(14);

    // 1a. Top Status Strip: Clock, Date, Battery/Power pill, Theme toggle
    {
        SYSTEMTIME st; GetLocalTime(&st);
        wchar_t timeBuf[16];
        if (g_widget24) swprintf_s(timeBuf, L"%02d:%02d", st.wHour, st.wMinute);
        else {
            int hr = st.wHour % 12; if (hr == 0) hr = 12;
            swprintf_s(timeBuf, L"%d:%02d %s", hr, st.wMinute, st.wHour >= 12 ? L"PM" : L"AM");
        }
        static const wchar_t* kDays[7] = { L"Sun", L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat" };
        static const wchar_t* kMons[12] = { L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec" };
        wchar_t dateBuf[32];
        swprintf_s(dateBuf, L"%s, %s %d", kDays[st.wDayOfWeek % 7], kMons[(st.wMonth - 1) % 12], st.wDay);

        DrawTextC(g, timeBuf, pal.text, RectF((REAL)lx, (REAL)ly, (REAL)Sc(110), (REAL)Sc(24)), 15.f, true, StringAlignmentNear);
        DrawTextC(g, dateBuf, pal.muted, RectF((REAL)lx, (REAL)(ly + Sc(22)), (REAL)Sc(130), (REAL)Sc(16)), 8.2f, false, StringAlignmentNear);

        // Right side: Dark/Light pill + Battery/Power EV gauge
        int modeW = Sc(56), modeH = Sc(24);
        RECT modeRc = { lx + lw - modeW, ly + Sc(4), lx + lw, ly + Sc(4) + modeH };
        bool mHot = TeslaIsHot(TD_THEME_TOGGLE, 0);
        TeslaFillRound(g, (REAL)modeRc.left, (REAL)modeRc.top, (REAL)modeW, (REAL)modeH, (REAL)Sc(12),
                       mHot ? pal.cardHover : pal.cardBg, mHot ? pal.borderHi : pal.border, 1.f);
        DrawTextC(g, pal.light ? L"DAY" : L"NIGHT", pal.text,
                  RectF((REAL)modeRc.left, (REAL)modeRc.top, (REAL)modeW, (REAL)modeH),
                  7.4f, true, StringAlignmentCenter);
        TeslaAddHit(TD_THEME_TOGGLE, 0, modeRc, L"Switch Tesla Day / Night mode");

        int batPct = g_batPct;
        bool batChg = g_batChg;
        bool hasBat = g_hasBattery;
        if (batPct < 0) {
            SYSTEM_POWER_STATUS sps = {};
            if (GetSystemPowerStatus(&sps) && !(sps.BatteryFlag & 128) && sps.BatteryFlag != 255) {
                hasBat = true; batPct = (int)sps.BatteryLifePercent; batChg = (sps.ACLineStatus == 1);
            }
        }
        int bpW = Sc(76), bpH = Sc(24);
        RECT bpRc = { modeRc.left - Sc(8) - bpW, ly + Sc(4), modeRc.left - Sc(8), ly + Sc(4) + bpH };
        TeslaFillRound(g, (REAL)bpRc.left, (REAL)bpRc.top, (REAL)bpW, (REAL)bpH, (REAL)Sc(12),
                       pal.cardBg, pal.border, 1.f);
        if (hasBat && batPct >= 0) {
            int bx = bpRc.left + Sc(8), by = bpRc.top + Sc(7), bw = Sc(22), bh = Sc(10);
            Pen bp(pal.light ? Color(160, 0x20, 0x24, 0x30) : Color(170, 255, 255, 255), 1.f);
            g.DrawRectangle(&bp, bx, by, bw, bh);
            int fw = imax(2, (bw - 2) * imax(0, imin(100, batPct)) / 100);
            SolidBrush fb(batPct <= 20 ? pal.crimson : pal.emerald);
            g.FillRectangle(&fb, bx + 1, by + 1, fw, bh - 2);
            wchar_t bb[16]; swprintf_s(bb, L"%d%%%s", batPct, batChg ? L"+" : L"");
            DrawTextC(g, bb, pal.text, RectF((REAL)(bx + bw + Sc(4)), (REAL)bpRc.top, (REAL)(bpW - bw - Sc(14)), (REAL)bpH),
                      7.8f, true, StringAlignmentNear);
        } else {
            SolidBrush fb(pal.emerald);
            g.FillEllipse(&fb, (REAL)(bpRc.left + Sc(10)), (REAL)(bpRc.top + Sc(8)), (REAL)Sc(8), (REAL)Sc(8));
            DrawTextC(g, L"AC PWR", pal.text, RectF((REAL)(bpRc.left + Sc(22)), (REAL)bpRc.top, (REAL)(bpW - Sc(26)), (REAL)bpH),
                      7.4f, true, StringAlignmentNear);
        }
        ly += Sc(44);
    }

    // 1b. PRND-style Virtual Desktop / Mode selector strip
    {
        int stripH = Sc(28);
        TeslaFillRound(g, (REAL)lx, (REAL)ly, (REAL)lw, (REAL)stripH, (REAL)Sc(10), pal.cardBg, pal.border, 1.f);
        if (g_vdCount > 1) {
            int nVd = imin(6, g_vdCount);
            int cellW = lw / nVd;
            for (int i = 0; i < nVd; ++i) {
                RECT vr = { lx + i * cellW + Sc(2), ly + Sc(2), lx + (i + 1) * cellW - Sc(2), ly + stripH - Sc(2) };
                bool cur = (i == g_vdCur);
                bool hot = TeslaIsHot(TD_VD, i);
                if (cur || hot)
                    TeslaFillRound(g, (REAL)vr.left, (REAL)vr.top, (REAL)(vr.right - vr.left), (REAL)(vr.bottom - vr.top),
                                   (REAL)Sc(8), cur ? pal.cardActive : pal.cardHover, Color(0, 0, 0, 0), 0.f);
                wchar_t lbl[16]; swprintf_s(lbl, L"D%d", i + 1);
                DrawTextC(g, lbl, cur ? RGB(255, 255, 255) : pal.muted,
                          RectF((REAL)vr.left, (REAL)vr.top, (REAL)(vr.right - vr.left), (REAL)(vr.bottom - vr.top)),
                          8.2f, cur, StringAlignmentCenter);
                TeslaAddHit(TD_VD, i, vr, L"Switch to virtual desktop " + std::to_wstring(i + 1));
            }
        } else {
            DrawTextC(g, L"P   R   N   D   \u00B7   OPEN DECK ACTIVE", pal.muted,
                      RectF((REAL)(lx + Sc(10)), (REAL)ly, (REAL)(lw - Sc(20)), (REAL)stripH),
                      7.6f, true, StringAlignmentCenter);
        }
        ly += stripH + Sc(10);
    }

    // 1c-1e. Balanced vertical layout between top strip and bottom quick-toggle block
    int quickH = Sc(88);
    int quickTop = leftRc.bottom - Sc(14) - quickH;
    int midAvail = quickTop - ly - Sc(10);
    bool hasDrives = !g_drives.empty();
    int drivesH = hasDrives ? Sc(58) : 0;
    int midGaps = hasDrives ? Sc(20) : Sc(10);
    int midNet = imax(Sc(140), midAvail - drivesH - midGaps);
    int clusterH = imax(Sc(150), midNet * 64 / 100);
    int sparkH = imax(Sc(70), midNet - clusterH);
    if (ly + clusterH + Sc(10) + sparkH + (hasDrives ? drivesH + Sc(10) : 0) > quickTop - Sc(8)) {
        sparkH = imax(Sc(60), quickTop - Sc(8) - ly - clusterH - Sc(10) - (hasDrives ? drivesH + Sc(10) : 0));
    }

    // 1c. Hero EV Telemetry Cluster
    {
        RECT clRc = { lx, ly, lx + lw, ly + clusterH };
        TeslaDrawVehicleCluster(g, pal, clRc, g_cpuPct, g_memPct);
        ly += clusterH + Sc(10);
    }

    // 1d. Live Sparkline Telemetry Graph
    if (sparkH >= Sc(56) && ly + sparkH <= quickTop - Sc(6)) {
        RECT spRc = { lx, ly, lx + lw, ly + sparkH };
        TeslaDrawSparkline(g, pal, spRc);
        ly += sparkH + Sc(10);
    }

    // 1e. Storage Drives Card (up to 2 mounted volumes, clickable to open in File Manager)
    if (hasDrives && ly + drivesH <= quickTop - Sc(6)) {
        RECT drRc = { lx, ly, lx + lw, ly + drivesH };
        TeslaFillRound(g, (REAL)drRc.left, (REAL)drRc.top, (REAL)lw, (REAL)drivesH, (REAL)Sc(12), pal.cardBg, pal.border, 1.f);
        int nd = imin(2, (int)g_drives.size());
        int colW = (lw - Sc(16) - (nd > 1 ? Sc(10) : 0)) / imax(1, nd);
        for (int i = 0; i < nd; ++i) {
            const WidgetDrive& d = g_drives[(size_t)i];
            int dx = lx + Sc(8) + i * (colW + Sc(10));
            RECT itemRc = { dx, ly + Sc(6), dx + colW, ly + drivesH - Sc(6) };
            bool hot = TeslaIsHot(TD_DRIVE, i);
            if (hot) TeslaFillRound(g, (REAL)itemRc.left, (REAL)itemRc.top, (REAL)colW, (REAL)(drivesH - Sc(12)),
                                    (REAL)Sc(8), pal.cardHover, pal.borderHi, 1.f);
            int usedPct = d.totalB ? (int)((d.totalB - d.freeB) * 100 / d.totalB) : 0;
            wchar_t freeBuf[32];
            double freeGb = (double)d.freeB / (1024.0 * 1024.0 * 1024.0);
            swprintf_s(freeBuf, L"%.0f GB free", freeGb);
            DrawTextC(g, d.name, pal.text, RectF((REAL)(dx + Sc(6)), (REAL)(ly + Sc(10)), (REAL)Sc(44), (REAL)Sc(16)), 8.6f, true, StringAlignmentNear);
            DrawTextC(g, freeBuf, pal.muted, RectF((REAL)(dx + Sc(44)), (REAL)(ly + Sc(10)), (REAL)(colW - Sc(50)), (REAL)Sc(16)), 7.6f, false, StringAlignmentFar);
            int bw = colW - Sc(12);
            TeslaFillRound(g, (REAL)(dx + Sc(6)), (REAL)(ly + Sc(34)), (REAL)bw, (REAL)Sc(5), (REAL)Sc(2.5f),
                           pal.light ? Color(32, 0, 0, 0) : Color(36, 255, 255, 255), Color(0, 0, 0, 0), 0.f);
            TeslaFillRound(g, (REAL)(dx + Sc(6)), (REAL)(ly + Sc(34)), (REAL)imax(Sc(4), bw * usedPct / 100), (REAL)Sc(5), (REAL)Sc(2.5f),
                           usedPct >= 90 ? pal.crimson : pal.autopilot, Color(0, 0, 0, 0), 0.f);
            TeslaAddHit(TD_DRIVE, i, itemRc, L"Open " + d.name + L"\\");
        }
    }

    // 1f. Bottom Left Quick Cockpit Toggles (3x2 pill buttons with crisp vector icons)
    {
        int qy = quickTop;
        int qh = imin(quickH, leftRc.bottom - Sc(14) - qy);
        if (qh >= Sc(54)) {
            struct QItem { int icon; const wchar_t* label; bool active; };
            QItem qi[6] = {
                { TI_SEARCH,   L"Search",   false },
                { TI_MOON,     L"Night",    g_nightLight },
                { TI_DND,      L"DND",      g_dnd },
                { TI_SETTINGS, L"Controls", false },
                { TI_SLIDERS,  L"Quick",    false },
                { TI_LOCK,     L"Lock",     false },
            };
            int cols = 3, rows = 2, bgap = Sc(8);
            int bw = (lw - (cols - 1) * bgap) / cols;
            int bh = (qh - (rows - 1) * bgap) / rows;
            for (int i = 0; i < 6; ++i) {
                int c = i % cols, r = i / cols;
                RECT br = { lx + c * (bw + bgap), qy + r * (bh + bgap),
                            lx + c * (bw + bgap) + bw, qy + r * (bh + bgap) + bh };
                bool hot = TeslaIsHot(TD_QUICK_TOGGLE, i);
                Color bg = qi[i].active ? pal.cardActive : (hot ? pal.cardHover : pal.cardBg);
                Color bd = qi[i].active ? pal.borderHi : (hot ? pal.borderHi : pal.border);
                COLORREF fg = qi[i].active ? RGB(255, 255, 255) : pal.text;
                TeslaFillRound(g, (REAL)br.left, (REAL)br.top, (REAL)bw, (REAL)bh, (REAL)Sc(11), bg, bd, 1.f);
                TeslaDrawVectorIcon(g, qi[i].icon, fg, RectF((REAL)(br.left + Sc(6)), (REAL)br.top, (REAL)Sc(24), (REAL)bh), (REAL)Sc(13));
                DrawTextC(g, qi[i].label, fg, RectF((REAL)(br.left + Sc(30)), (REAL)br.top, (REAL)(bw - Sc(34)), (REAL)bh),
                          8.2f, qi[i].active, StringAlignmentNear);
                TeslaAddHit(TD_QUICK_TOGGLE, i, br, qi[i].label);
            }
        }
    }

    // =========================================================================
    // 2. RIGHT PANE: OPEN DECK WORKSPACE
    // =========================================================================
    TeslaFillRound(g, (REAL)rightRc.left, (REAL)rightRc.top, (REAL)rightW, (REAL)contentH, (REAL)Sc(18),
                   pal.rightBg, pal.border, 1.f);

    int rx = rightRc.left + Sc(16);
    int rw = rightW - Sc(32);
    int ry = rightRc.top + Sc(14);

    // 2a. Top Header Bar: Tesla Nav-style Search Pill + Deck Mode Tabs
    {
        int hdrH = Sc(38);
        int tabAreaW = Sc(250);
        int srchW = imax(Sc(160), rw - tabAreaW - Sc(12));
        RECT srchRc = { rx, ry, rx + srchW, ry + hdrH };
        bool sHot = TeslaIsHot(TD_SEARCH, 0);
        TeslaFillRound(g, (REAL)srchRc.left, (REAL)srchRc.top, (REAL)srchW, (REAL)hdrH, (REAL)Sc(19),
                       sHot ? pal.cardHover : pal.cardBg, sHot ? pal.borderHi : pal.border, 1.f);
        TeslaDrawVectorIcon(g, TI_SEARCH, pal.muted, RectF((REAL)(srchRc.left + Sc(12)), (REAL)srchRc.top, (REAL)Sc(24), (REAL)hdrH), (REAL)Sc(13));
        DrawTextC(g, L"Navigate apps, files & commands...", pal.muted,
                  RectF((REAL)(srchRc.left + Sc(40)), (REAL)srchRc.top, (REAL)(srchW - Sc(104)), (REAL)hdrH),
                  9.2f, false, StringAlignmentNear);
        DrawTextC(g, L"Alt+Space", pal.dim,
                  RectF((REAL)(srchRc.right - Sc(72)), (REAL)srchRc.top, (REAL)Sc(60), (REAL)hdrH),
                  7.4f, false, StringAlignmentFar);
        TeslaAddHit(TD_SEARCH, 0, srchRc, L"Open Spotlight Search");

        int tx0 = srchRc.right + Sc(12);
        int tw = rw - srchW - Sc(12);
        TeslaFillRound(g, (REAL)tx0, (REAL)ry, (REAL)tw, (REAL)hdrH, (REAL)Sc(19), pal.cardBg, pal.border, 1.f);
        static const wchar_t* kTabs[3] = { L"Open Deck", L"Apps", L"Controls" };
        int segW = tw / 3;
        for (int i = 0; i < 3; ++i) {
            RECT tr = { tx0 + i * segW + Sc(3), ry + Sc(3), tx0 + (i + 1) * segW - Sc(3), ry + hdrH - Sc(3) };
            bool sel = (g_teslaTab == i);
            bool hot = TeslaIsHot(TD_TAB, i);
            if (sel || hot)
                TeslaFillRound(g, (REAL)tr.left, (REAL)tr.top, (REAL)(tr.right - tr.left), (REAL)(tr.bottom - tr.top),
                               (REAL)Sc(16), sel ? pal.cardActive : pal.cardHover, Color(0, 0, 0, 0), 0.f);
            DrawTextC(g, kTabs[i], sel ? RGB(255, 255, 255) : pal.muted,
                      RectF((REAL)tr.left, (REAL)tr.top, (REAL)(tr.right - tr.left), (REAL)(tr.bottom - tr.top)),
                      8.4f, sel, StringAlignmentCenter);
            TeslaAddHit(TD_TAB, i, tr, kTabs[i]);
        }
        ry += hdrH + Sc(12);
    }

    int deckBot = rightRc.bottom - Sc(14);
    int remH = deckBot - ry;

    if (g_teslaTab == 0) {
        // ---- TAB 0: OVERVIEW (Media + Weather Split Row + Open Deck System Pads + App Deck) ----
        int topRowH = imax(Sc(108), imin(Sc(132), remH * 30 / 100));
        int mediaW = (rw - Sc(12)) * 56 / 100;
        int wxW = rw - Sc(12) - mediaW;

        // 2b. Tesla Now Playing Media Card
        {
            RECT mRc = { rx, ry, rx + mediaW, ry + topRowH };
            TeslaFillRound(g, (REAL)mRc.left, (REAL)mRc.top, (REAL)mediaW, (REAL)topRowH, (REAL)Sc(14), pal.cardBg, pal.border, 1.f);
            int artS = imin(topRowH - Sc(24), Sc(74));
            int ax = mRc.left + Sc(14), ay = mRc.top + (topRowH - artS) / 2;
            if (g_mediaThumb) {
                g.DrawImage(g_mediaThumb, ax, ay, artS, artS);
            } else {
                TeslaFillRound(g, (REAL)ax, (REAL)ay, (REAL)artS, (REAL)artS, (REAL)Sc(12),
                               Color(44, pal.accent.GetR(), pal.accent.GetG(), pal.accent.GetB()), pal.borderHi, 1.f);
                TeslaDrawVectorIcon(g, TI_MUSIC, pal.text, RectF((REAL)ax, (REAL)ay, (REAL)artS, (REAL)artS), (REAL)Sc(24));
            }
            int tx = ax + artS + Sc(14);
            int tw = mRc.right - tx - Sc(14);
            std::wstring title = !g_mediaTitle.empty() ? g_mediaTitle
                               : (!g_mediaTrack.empty() ? g_mediaTrack : L"Ready to Play");
            std::wstring sub = !g_mediaArtist.empty() ? g_mediaArtist
                             : (!g_mediaApp.empty() ? g_mediaApp : L"Tesla Open Deck Media");
            DrawTextC(g, L"MEDIA", pal.dim, RectF((REAL)tx, (REAL)(mRc.top + Sc(10)), (REAL)tw, (REAL)Sc(14)), 7.2f, true, StringAlignmentNear);
            DrawTextC(g, title, pal.text, RectF((REAL)tx, (REAL)(mRc.top + Sc(24)), (REAL)tw, (REAL)Sc(22)), 10.5f, true, StringAlignmentNear);
            DrawTextC(g, sub, pal.muted, RectF((REAL)tx, (REAL)(mRc.top + Sc(46)), (REAL)tw, (REAL)Sc(18)), 8.4f, false, StringAlignmentNear);

            // Media Transport Controls (Prev / Play-Pause / Next)
            int btnS = Sc(30), btnGap = Sc(8);
            int by = mRc.bottom - Sc(12) - btnS;
            const int mIcons[3] = { TI_PREV, g_mediaPlaying ? TI_PAUSE : TI_PLAY, TI_NEXT };
            for (int i = 0; i < 3; ++i) {
                RECT br = { tx + i * (btnS + btnGap), by, tx + i * (btnS + btnGap) + btnS, by + btnS };
                bool hot = TeslaIsHot(TD_MEDIA, i);
                Color bg = (i == 1) ? (hot ? pal.accent : pal.cardActive) : (hot ? pal.cardHover : pal.rightBg);
                TeslaFillRound(g, (REAL)br.left, (REAL)br.top, (REAL)btnS, (REAL)btnS, (REAL)(btnS / 2),
                               bg, hot ? pal.borderHi : pal.border, 1.f);
                TeslaDrawVectorIcon(g, mIcons[i], (i == 1) ? RGB(255, 255, 255) : pal.text,
                                    RectF((REAL)br.left, (REAL)br.top, (REAL)btnS, (REAL)btnS), (REAL)Sc(11));
                TeslaAddHit(TD_MEDIA, i, br, i == 0 ? L"Previous track" : (i == 1 ? L"Play / Pause" : L"Next track"));
            }
            int progX = tx + 3 * (btnS + btnGap) + Sc(8);
            int progW = mRc.right - Sc(14) - progX;
            if (progW >= Sc(44)) {
                int py = by + btnS / 2 - Sc(2);
                TeslaFillRound(g, (REAL)progX, (REAL)py, (REAL)progW, (REAL)Sc(4), (REAL)Sc(2),
                               pal.light ? Color(36, 0, 0, 0) : Color(40, 255, 255, 255), Color(0, 0, 0, 0), 0.f);
                int pct = (g_mediaEndSec > 0) ? imax(0, imin(100, g_mediaPosSec * 100 / g_mediaEndSec)) : (g_mediaPlaying ? 35 : 0);
                if (pct > 0)
                    TeslaFillRound(g, (REAL)progX, (REAL)py, (REAL)imax(Sc(4), progW * pct / 100), (REAL)Sc(4), (REAL)Sc(2),
                                   pal.accent, Color(0, 0, 0, 0), 0.f);
            }
        }

        // 2c. Tesla Environment / Weather & Network Card
        {
            RECT wRc = { rx + mediaW + Sc(12), ry, rx + rw, ry + topRowH };
            bool wHot = TeslaIsHot(TD_WEATHER, 0);
            TeslaFillRound(g, (REAL)wRc.left, (REAL)wRc.top, (REAL)wxW, (REAL)topRowH, (REAL)Sc(14),
                           wHot ? pal.cardHover : pal.cardBg, wHot ? pal.borderHi : pal.border, 1.f);
            DrawTextC(g, L"ENVIRONMENT", pal.dim,
                      RectF((REAL)(wRc.left + Sc(14)), (REAL)(wRc.top + Sc(10)), (REAL)(wxW - Sc(28)), (REAL)Sc(14)),
                      7.2f, true, StringAlignmentNear);
            std::wstring tempStr = g_wx.temp != INT_MIN ? (std::to_wstring(g_wx.temp) + L"\u00B0C") : L"--\u00B0C";
            std::wstring descStr = !g_wx.desc.empty() ? g_wx.desc : L"Local Climate";
            std::wstring cityStr = !g_wx.city.empty() ? g_wx.city : (!g_ipAddr.empty() ? (L"IP " + g_ipAddr) : L"Click for Calendar");
            DrawTextC(g, tempStr, pal.text,
                      RectF((REAL)(wRc.left + Sc(14)), (REAL)(wRc.top + Sc(24)), (REAL)Sc(110), (REAL)Sc(38)),
                      22.f, true, StringAlignmentNear);
            DrawTextC(g, descStr, pal.text,
                      RectF((REAL)(wRc.left + Sc(14)), (REAL)(wRc.top + Sc(64)), (REAL)(wxW - Sc(28)), (REAL)Sc(18)),
                      8.8f, false, StringAlignmentNear);
            DrawTextC(g, cityStr, pal.muted,
                      RectF((REAL)(wRc.left + Sc(14)), (REAL)(wRc.bottom - Sc(24)), (REAL)(wxW - Sc(28)), (REAL)Sc(16)),
                      7.8f, false, StringAlignmentNear);
            TeslaAddHit(TD_WEATHER, 0, wRc, L"Open Calendar & Refresh Weather");
        }

        ry += topRowH + Sc(14);

        // 2d. Open Deck Action Pads (Stream-Deck / Tesla Control Grid - 4x2 tactile pads)
        int availDeckH = deckBot - ry;
        if (availDeckH >= Sc(100)) {
            DrawTextC(g, L"OPEN DECK CONTROLS", pal.dim,
                      RectF((REAL)rx, (REAL)ry, (REAL)Sc(200), (REAL)Sc(16)), 7.5f, true, StringAlignmentNear);
            ry += Sc(20);

            struct DeckAct { int icon; const wchar_t* label; COLORREF tint; bool active; };
            DeckAct acts[8] = {
                { TI_FOLDER,   L"Files",       RGB(0x3B, 0x82, 0xF6), false },
                { TI_TERMINAL, L"Terminal",    RGB(0x10, 0xB9, 0x81), false },
                { TI_GRID,     L"Launchpad",   RGB(0x8B, 0x5C, 0xF6), false },
                { TI_MISSION,  L"Mission",     RGB(0x06, 0xB6, 0xD4), false },
                { TI_PULSE,    L"Task Mgr",    RGB(0xF5, 0x9E, 0x0B), false },
                { TI_WIDGETS,  L"Widgets",     RGB(0xEC, 0x48, 0x99), g_widgetsOn != 0 },
                { TI_ZONES,    L"Snap Zones",  RGB(0x63, 0x66, 0xF1), false },
                { TI_DESKTOP,  L"Std Desktop", RGB(0x64, 0x74, 0x8B), false },
            };
            int aCols = 4, aRows = 2, agap = Sc(10);
            int padW = (rw - (aCols - 1) * agap) / aCols;
            int padH = imax(Sc(52), imin(Sc(74), (deckBot - ry) * 42 / 100 / aRows));
            for (int i = 0; i < 8; ++i) {
                int c = i % aCols, r = i / aCols;
                RECT pr = { rx + c * (padW + agap), ry + r * (padH + agap),
                            rx + c * (padW + agap) + padW, ry + r * (padH + agap) + padH };
                bool hot = TeslaIsHot(TD_ACTION, i);
                Color bg = acts[i].active ? Color(48, GetRValue(acts[i].tint), GetGValue(acts[i].tint), GetBValue(acts[i].tint))
                                          : (hot ? pal.cardHover : pal.cardBg);
                Color bd = (hot || acts[i].active)
                    ? Color(165, GetRValue(acts[i].tint), GetGValue(acts[i].tint), GetBValue(acts[i].tint))
                    : pal.border;
                TeslaFillRound(g, (REAL)pr.left, (REAL)pr.top, (REAL)padW, (REAL)padH, (REAL)Sc(13), bg, bd, 1.f);

                int icS = Sc(30);
                int ix = pr.left + Sc(12), iy = pr.top + (padH - icS) / 2;
                TeslaFillRound(g, (REAL)ix, (REAL)iy, (REAL)icS, (REAL)icS, (REAL)Sc(9),
                               Color(48, GetRValue(acts[i].tint), GetGValue(acts[i].tint), GetBValue(acts[i].tint)),
                               Color(0, 0, 0, 0), 0.f);
                TeslaDrawVectorIcon(g, acts[i].icon, acts[i].tint, RectF((REAL)ix, (REAL)iy, (REAL)icS, (REAL)icS), (REAL)Sc(15));
                DrawTextC(g, acts[i].label, pal.text,
                          RectF((REAL)(ix + icS + Sc(10)), (REAL)pr.top, (REAL)(padW - icS - Sc(26)), (REAL)padH),
                          9.f, true, StringAlignmentNear);
                TeslaAddHit(TD_ACTION, i, pr, acts[i].label);
            }
            ry += aRows * padH + (aRows - 1) * agap + Sc(14);
        }

        // 2e. App Deck Row(s) from g_apps (instant 1-click launch with real app icons)
        int appsRemH = deckBot - ry;
        if (appsRemH >= Sc(76) && !g_apps.empty()) {
            int hdrY = ry;
            DrawTextC(g, L"APP DECK", pal.dim,
                      RectF((REAL)rx, (REAL)hdrY, (REAL)Sc(140), (REAL)Sc(18)), 7.5f, true, StringAlignmentNear);
            int cols = imax(4, imin(6, rw / Sc(112)));
            int agap = Sc(10);
            int rows = imax(1, imin(2, (appsRemH - Sc(22) + agap) / (Sc(72) + agap)));
            int perPage = cols * rows;
            int totalPages = imax(1, ((int)g_apps.size() + perPage - 1) / perPage);
            if (g_teslaPage >= totalPages) g_teslaPage = 0;
            if (g_teslaPage < 0) g_teslaPage = totalPages - 1;

            if (totalPages > 1) {
                int pbW = Sc(24), pbH = Sc(18);
                RECT nextRc = { rx + rw - pbW, hdrY, rx + rw, hdrY + pbH };
                RECT prevRc = { nextRc.left - Sc(54) - pbW, hdrY, nextRc.left - Sc(54), hdrY + pbH };
                TeslaFillRound(g, (REAL)prevRc.left, (REAL)prevRc.top, (REAL)pbW, (REAL)pbH, (REAL)Sc(6),
                               TeslaIsHot(TD_PAGE, -1) ? pal.cardHover : pal.cardBg, pal.border, 1.f);
                DrawTextC(g, L"<", pal.text, RectF((REAL)prevRc.left, (REAL)prevRc.top, (REAL)pbW, (REAL)pbH), 9.f, true, StringAlignmentCenter);
                TeslaAddHit(TD_PAGE, -1, prevRc, L"Previous app deck page");

                wchar_t pgBuf[24]; swprintf_s(pgBuf, L"%d / %d", g_teslaPage + 1, totalPages);
                DrawTextC(g, pgBuf, pal.muted, RectF((REAL)prevRc.right, (REAL)hdrY, (REAL)Sc(54), (REAL)pbH), 7.8f, false, StringAlignmentCenter);

                TeslaFillRound(g, (REAL)nextRc.left, (REAL)nextRc.top, (REAL)pbW, (REAL)pbH, (REAL)Sc(6),
                               TeslaIsHot(TD_PAGE, 1) ? pal.cardHover : pal.cardBg, pal.border, 1.f);
                DrawTextC(g, L">", pal.text, RectF((REAL)nextRc.left, (REAL)nextRc.top, (REAL)pbW, (REAL)pbH), 9.f, true, StringAlignmentCenter);
                TeslaAddHit(TD_PAGE, 1, nextRc, L"Next app deck page");
            }
            ry += Sc(22);

            int tileW = (rw - (cols - 1) * agap) / cols;
            int tileH = imin(Sc(86), (deckBot - ry - (rows - 1) * agap) / rows);
            int startIdx = g_teslaPage * perPage;
            int endIdx = imin((int)g_apps.size(), startIdx + perPage);
            for (int idx = startIdx; idx < endIdx; ++idx) {
                int local = idx - startIdx;
                int c = local % cols, r = local / cols;
                RECT tr = { rx + c * (tileW + agap), ry + r * (tileH + agap),
                            rx + c * (tileW + agap) + tileW, ry + r * (tileH + agap) + tileH };
                bool hot = TeslaIsHot(TD_APP, idx);
                TeslaFillRound(g, (REAL)tr.left, (REAL)tr.top, (REAL)tileW, (REAL)tileH, (REAL)Sc(13),
                               hot ? pal.cardHover : pal.cardBg, hot ? pal.borderHi : pal.border, 1.f);
                int icS = imin(Sc(32), tileH - Sc(34));
                if (icS >= 16 && g_apps[(size_t)idx].icon) {
                    DrawIconEx(mem, tr.left + (tileW - icS) / 2, tr.top + Sc(10),
                               g_apps[(size_t)idx].icon, icS, icS, 0, nullptr, DI_NORMAL);
                } else {
                    TeslaDrawVectorIcon(g, TI_APP, pal.muted, RectF((REAL)tr.left, (REAL)(tr.top + Sc(8)), (REAL)tileW, (REAL)Sc(28)), (REAL)Sc(16));
                }
                DrawTextC(g, g_apps[(size_t)idx].label, pal.text,
                          RectF((REAL)(tr.left + Sc(6)), (REAL)(tr.bottom - Sc(24)), (REAL)(tileW - Sc(12)), (REAL)Sc(18)),
                          8.f, false, StringAlignmentCenter);
                TeslaAddHit(TD_APP, idx, tr, g_apps[(size_t)idx].label);
            }
        }
    } else if (g_teslaTab == 1) {
        // ---- TAB 1: FULL APPS DECK ----
        int cols = imax(4, imin(6, rw / Sc(116)));
        int agap = Sc(10);
        int rows = imax(2, imin(5, (remH - Sc(28) + agap) / (Sc(86) + agap)));
        int perPage = cols * rows;
        int totalPages = imax(1, ((int)g_apps.size() + perPage - 1) / perPage);
        if (g_teslaPage >= totalPages) g_teslaPage = 0;
        if (g_teslaPage < 0) g_teslaPage = totalPages - 1;

        wchar_t hdrBuf[64]; swprintf_s(hdrBuf, L"ALL APPLICATIONS (%d)", (int)g_apps.size());
        DrawTextC(g, hdrBuf, pal.dim, RectF((REAL)rx, (REAL)ry, (REAL)Sc(240), (REAL)Sc(20)), 7.8f, true, StringAlignmentNear);
        if (totalPages > 1) {
            int pbW = Sc(26), pbH = Sc(20);
            RECT nextRc = { rx + rw - pbW, ry, rx + rw, ry + pbH };
            RECT prevRc = { nextRc.left - Sc(58) - pbW, ry, nextRc.left - Sc(58), ry + pbH };
            TeslaFillRound(g, (REAL)prevRc.left, (REAL)prevRc.top, (REAL)pbW, (REAL)pbH, (REAL)Sc(6),
                           TeslaIsHot(TD_PAGE, -1) ? pal.cardHover : pal.cardBg, pal.border, 1.f);
            DrawTextC(g, L"<", pal.text, RectF((REAL)prevRc.left, (REAL)prevRc.top, (REAL)pbW, (REAL)pbH), 9.5f, true, StringAlignmentCenter);
            TeslaAddHit(TD_PAGE, -1, prevRc, L"Previous page");
            wchar_t pgBuf[24]; swprintf_s(pgBuf, L"%d / %d", g_teslaPage + 1, totalPages);
            DrawTextC(g, pgBuf, pal.muted, RectF((REAL)prevRc.right, (REAL)ry, (REAL)Sc(58), (REAL)pbH), 8.f, false, StringAlignmentCenter);
            TeslaFillRound(g, (REAL)nextRc.left, (REAL)nextRc.top, (REAL)pbW, (REAL)pbH, (REAL)Sc(6),
                           TeslaIsHot(TD_PAGE, 1) ? pal.cardHover : pal.cardBg, pal.border, 1.f);
            DrawTextC(g, L">", pal.text, RectF((REAL)nextRc.left, (REAL)nextRc.top, (REAL)pbW, (REAL)pbH), 9.5f, true, StringAlignmentCenter);
            TeslaAddHit(TD_PAGE, 1, nextRc, L"Next page");
        }
        ry += Sc(26);
        int tileW = (rw - (cols - 1) * agap) / cols;
        int tileH = imax(Sc(68), (deckBot - ry - (rows - 1) * agap) / rows);
        int startIdx = g_teslaPage * perPage;
        int endIdx = imin((int)g_apps.size(), startIdx + perPage);
        for (int idx = startIdx; idx < endIdx; ++idx) {
            int local = idx - startIdx;
            int c = local % cols, r = local / cols;
            RECT tr = { rx + c * (tileW + agap), ry + r * (tileH + agap),
                        rx + c * (tileW + agap) + tileW, ry + r * (tileH + agap) + tileH };
            bool hot = TeslaIsHot(TD_APP, idx);
            TeslaFillRound(g, (REAL)tr.left, (REAL)tr.top, (REAL)tileW, (REAL)tileH, (REAL)Sc(13),
                           hot ? pal.cardHover : pal.cardBg, hot ? pal.borderHi : pal.border, 1.f);
            int icS = imin(Sc(36), tileH - Sc(34));
            if (icS >= 16 && g_apps[(size_t)idx].icon) {
                DrawIconEx(mem, tr.left + (tileW - icS) / 2, tr.top + Sc(12),
                           g_apps[(size_t)idx].icon, icS, icS, 0, nullptr, DI_NORMAL);
            } else {
                TeslaDrawVectorIcon(g, TI_APP, pal.muted, RectF((REAL)tr.left, (REAL)(tr.top + Sc(10)), (REAL)tileW, (REAL)Sc(30)), (REAL)Sc(18));
            }
            DrawTextC(g, g_apps[(size_t)idx].label, pal.text,
                      RectF((REAL)(tr.left + Sc(6)), (REAL)(tr.bottom - Sc(24)), (REAL)(tileW - Sc(12)), (REAL)Sc(18)),
                      8.2f, false, StringAlignmentCenter);
            TeslaAddHit(TD_APP, idx, tr, g_apps[(size_t)idx].label);
        }
        if (g_apps.empty()) {
            DrawTextC(g, L"Indexing Start Menu applications...", pal.muted,
                      RectF((REAL)rx, (REAL)(ry + Sc(40)), (REAL)rw, (REAL)Sc(28)), 10.f, false, StringAlignmentCenter);
        }
    } else {
        // ---- TAB 2: TESLA COCKPIT CONTROLS & DISPLAY ----
        DrawTextC(g, L"SYSTEM & DISPLAY CONTROLS", pal.dim,
                  RectF((REAL)rx, (REAL)ry, (REAL)Sc(260), (REAL)Sc(18)), 7.8f, true, StringAlignmentNear);
        ry += Sc(24);

        int cardH = Sc(74), cgap = Sc(12);
        int halfW = (rw - cgap) / 2;

        // Volume card
        {
            RECT vr = { rx, ry, rx + halfW, ry + cardH };
            TeslaFillRound(g, (REAL)vr.left, (REAL)vr.top, (REAL)halfW, (REAL)cardH, (REAL)Sc(14), pal.cardBg, pal.border, 1.f);
            DrawTextC(g, L"AUDIO OUTPUT", pal.dim, RectF((REAL)(vr.left + Sc(14)), (REAL)(vr.top + Sc(10)), (REAL)Sc(120), (REAL)Sc(14)), 7.2f, true);
            std::wstring vb = g_volMute ? L"Muted" : (g_volPct >= 0 ? (std::to_wstring(g_volPct) + L"%") : L"--%");
            DrawTextC(g, vb, pal.text, RectF((REAL)(vr.left + Sc(14)), (REAL)(vr.top + Sc(28)), (REAL)Sc(110), (REAL)Sc(30)), 16.f, true);

            int bS = Sc(34), bx = vr.right - Sc(14) - 3 * bS - Sc(12), by = vr.top + (cardH - bS) / 2;
            for (int i = 0; i < 3; ++i) {
                int arg = i - 1;
                RECT br = { bx + i * (bS + Sc(6)), by, bx + i * (bS + Sc(6)) + bS, by + bS };
                bool hot = TeslaIsHot(TD_VOL, arg);
                TeslaFillRound(g, (REAL)br.left, (REAL)br.top, (REAL)bS, (REAL)bS, (REAL)Sc(10),
                               hot ? pal.cardHover : pal.rightBg, hot ? pal.borderHi : pal.border, 1.f);
                if (i == 1) TeslaDrawVectorIcon(g, g_volMute ? TI_MUTE : TI_SPEAKER, g_volMute ? RGB(0xE8, 0x21, 0x27) : pal.text, RectF((REAL)br.left, (REAL)br.top, (REAL)bS, (REAL)bS), (REAL)Sc(14));
                else DrawTextC(g, i == 0 ? L"-" : L"+", pal.text, RectF((REAL)br.left, (REAL)br.top, (REAL)bS, (REAL)bS), 14.f, true, StringAlignmentCenter);
                TeslaAddHit(TD_VOL, arg, br, i == 0 ? L"Volume Down" : (i == 1 ? L"Mute / Unmute" : L"Volume Up"));
            }
        }

        // Brightness card
        {
            RECT br0 = { rx + halfW + cgap, ry, rx + rw, ry + cardH };
            TeslaFillRound(g, (REAL)br0.left, (REAL)br0.top, (REAL)halfW, (REAL)cardH, (REAL)Sc(14), pal.cardBg, pal.border, 1.f);
            DrawTextC(g, L"DISPLAY BRIGHTNESS", pal.dim, RectF((REAL)(br0.left + Sc(14)), (REAL)(br0.top + Sc(10)), (REAL)Sc(150), (REAL)Sc(14)), 7.2f, true);
            std::wstring bb = (g_brState == 1 && g_brPct >= 0) ? (std::to_wstring(g_brPct) + L"%") : L"Auto";
            DrawTextC(g, bb, pal.text, RectF((REAL)(br0.left + Sc(14)), (REAL)(br0.top + Sc(28)), (REAL)Sc(110), (REAL)Sc(30)), 16.f, true);

            int bS = Sc(34), bx = br0.right - Sc(14) - 2 * bS - Sc(6), by = br0.top + (cardH - bS) / 2;
            for (int i = 0; i < 2; ++i) {
                int arg = (i == 0) ? -1 : 1;
                RECT br = { bx + i * (bS + Sc(6)), by, bx + i * (bS + Sc(6)) + bS, by + bS };
                bool hot = TeslaIsHot(TD_BRIGHT, arg);
                TeslaFillRound(g, (REAL)br.left, (REAL)br.top, (REAL)bS, (REAL)bS, (REAL)Sc(10),
                               hot ? pal.cardHover : pal.rightBg, hot ? pal.borderHi : pal.border, 1.f);
                DrawTextC(g, i == 0 ? L"-" : L"+", pal.text, RectF((REAL)br.left, (REAL)br.top, (REAL)bS, (REAL)bS), 14.f, true, StringAlignmentCenter);
                TeslaAddHit(TD_BRIGHT, arg, br, i == 0 ? L"Decrease Brightness" : L"Increase Brightness");
            }
        }
        ry += cardH + Sc(14);

        // Cockpit Style & Shell Preferences Card
        int infoH = imin(Sc(148), deckBot - ry);
        if (infoH >= Sc(70)) {
            RECT ir = { rx, ry, rx + rw, ry + infoH };
            TeslaFillRound(g, (REAL)ir.left, (REAL)ir.top, (REAL)rw, (REAL)infoH, (REAL)Sc(14), pal.cardBg, pal.border, 1.f);
            DrawTextC(g, L"TESLA OPEN DECK APPEARANCE", pal.dim,
                      RectF((REAL)(ir.left + Sc(16)), (REAL)(ir.top + Sc(12)), (REAL)(rw - Sc(32)), (REAL)Sc(16)), 7.5f, true);
            DrawTextC(g, L"Switch between Day / Night cockpit, return to Standard Desktop icons, or open Desktop Style & Era Theme options.",
                      pal.muted, RectF((REAL)(ir.left + Sc(16)), (REAL)(ir.top + Sc(34)), (REAL)(rw - Sc(32)), (REAL)Sc(36)), 9.f, false, StringAlignmentNear, true);

            int btnW = Sc(152), btnH = Sc(34), bx = ir.left + Sc(16), by = ir.bottom - Sc(14) - btnH;
            RECT b1 = { bx, by, bx + btnW, by + btnH };
            TeslaFillRound(g, (REAL)b1.left, (REAL)b1.top, (REAL)btnW, (REAL)btnH, (REAL)Sc(10),
                           TeslaIsHot(TD_THEME_TOGGLE, 1) ? pal.cardHover : pal.cardActive, pal.borderHi, 1.f);
            DrawTextC(g, pal.light ? L"Switch to Night Mode" : L"Switch to Day Mode", RGB(255, 255, 255),
                      RectF((REAL)b1.left, (REAL)b1.top, (REAL)btnW, (REAL)btnH), 8.6f, true, StringAlignmentCenter);
            TeslaAddHit(TD_THEME_TOGGLE, 1, b1, L"Toggle Day / Night Tesla Cockpit");

            RECT b2 = { b1.right + Sc(10), by, b1.right + Sc(10) + btnW, by + btnH };
            TeslaFillRound(g, (REAL)b2.left, (REAL)b2.top, (REAL)btnW, (REAL)btnH, (REAL)Sc(10),
                           TeslaIsHot(TD_ACTION, 7) ? pal.cardHover : pal.rightBg, pal.border, 1.f);
            DrawTextC(g, L"Standard Desktop", pal.text,
                      RectF((REAL)b2.left, (REAL)b2.top, (REAL)btnW, (REAL)btnH), 8.6f, false, StringAlignmentCenter);
            TeslaAddHit(TD_ACTION, 7, b2, L"Switch back to Standard Desktop icons");

            RECT b3 = { b2.right + Sc(10), by, b2.right + Sc(10) + btnW, by + btnH };
            if (b3.right <= ir.right - Sc(12)) {
                TeslaFillRound(g, (REAL)b3.left, (REAL)b3.top, (REAL)btnW, (REAL)btnH, (REAL)Sc(10),
                               TeslaIsHot(TD_DESK_MENU, 0) ? pal.cardHover : pal.rightBg, pal.border, 1.f);
                DrawTextC(g, L"Desktop Styles...", pal.text,
                          RectF((REAL)b3.left, (REAL)b3.top, (REAL)btnW, (REAL)btnH), 8.6f, false, StringAlignmentCenter);
                TeslaAddHit(TD_DESK_MENU, 0, b3, L"Open Desktop Style & Personalize menu");
            }
        }
    }

    // =========================================================================
    // 3. BOTTOM FLOATING TESLA DOCK BAR
    // =========================================================================
    {
        RECT dockRc = { wl + pad, wb - pad - dockH, wr - pad, wb - pad };
        int dockW = dockRc.right - dockRc.left;
        TeslaFillRound(g, (REAL)dockRc.left, (REAL)dockRc.top, (REAL)dockW, (REAL)dockH, (REAL)Sc(18),
                       pal.dockBg, pal.border, 1.f);

        int iconS = Sc(38), iy = dockRc.top + (dockH - iconS) / 2;

        // Left dock cluster: Settings, App Drawer, Search
        const int dIcons[3] = { TI_SETTINGS, TI_GRID, TI_SEARCH };
        const wchar_t* dTips[3] = { L"StarDesktop Settings", L"Launchpad App Drawer", L"Spotlight Search" };
        int dx = dockRc.left + Sc(14);
        for (int i = 0; i < 3; ++i) {
            RECT dr = { dx, iy, dx + iconS, iy + iconS };
            bool hot = TeslaIsHot(TD_DOCK_CMD, i);
            TeslaFillRound(g, (REAL)dr.left, (REAL)dr.top, (REAL)iconS, (REAL)iconS, (REAL)Sc(12),
                           hot ? pal.cardHover : pal.cardBg, hot ? pal.borderHi : Color(0, 0, 0, 0), 1.f);
            TeslaDrawVectorIcon(g, dIcons[i], pal.text, RectF((REAL)dr.left, (REAL)dr.top, (REAL)iconS, (REAL)iconS), (REAL)Sc(16));
            TeslaAddHit(TD_DOCK_CMD, i, dr, dTips[i]);
            dx += iconS + Sc(8);
        }

        // Right dock cluster: Volume stepper (- | speaker+pct | +) + Power/Quick Settings
        int volBtnS = Sc(32);
        int rightClusterW = Sc(168) + iconS + Sc(14);
        int rxEnd = dockRc.right - Sc(14);
        {
            RECT pwrRc = { rxEnd - iconS, iy, rxEnd, iy + iconS };
            bool pHot = TeslaIsHot(TD_DOCK_CMD, 3);
            TeslaFillRound(g, (REAL)pwrRc.left, (REAL)pwrRc.top, (REAL)iconS, (REAL)iconS, (REAL)Sc(12),
                           pHot ? Color(220, 0xE8, 0x21, 0x27) : pal.cardBg, pHot ? pal.crimson : pal.border, 1.f);
            TeslaDrawVectorIcon(g, TI_POWER, pHot ? RGB(255, 255, 255) : pal.text,
                                RectF((REAL)pwrRc.left, (REAL)pwrRc.top, (REAL)iconS, (REAL)iconS), (REAL)Sc(16));
            TeslaAddHit(TD_DOCK_CMD, 3, pwrRc, L"Quick Settings & Power");

            int vx1 = pwrRc.left - Sc(12);
            int vPillW = Sc(146), vPillH = Sc(36);
            int vx0 = vx1 - vPillW, vy0 = dockRc.top + (dockH - vPillH) / 2;
            TeslaFillRound(g, (REAL)vx0, (REAL)vy0, (REAL)vPillW, (REAL)vPillH, (REAL)Sc(12), pal.cardBg, pal.border, 1.f);

            RECT vMinus = { vx0 + Sc(2), vy0 + Sc(2), vx0 + volBtnS + Sc(2), vy0 + vPillH - Sc(2) };
            RECT vPlus  = { vx1 - volBtnS - Sc(2), vy0 + Sc(2), vx1 - Sc(2), vy0 + vPillH - Sc(2) };
            RECT vMid   = { vMinus.right, vy0 + Sc(2), vPlus.left, vy0 + vPillH - Sc(2) };

            if (TeslaIsHot(TD_VOL, -2))
                TeslaFillRound(g, (REAL)vMinus.left, (REAL)vMinus.top, (REAL)(vMinus.right - vMinus.left), (REAL)(vMinus.bottom - vMinus.top), (REAL)Sc(9), pal.cardHover, Color(0, 0, 0, 0), 0.f);
            if (TeslaIsHot(TD_VOL, 2))
                TeslaFillRound(g, (REAL)vPlus.left, (REAL)vPlus.top, (REAL)(vPlus.right - vPlus.left), (REAL)(vPlus.bottom - vPlus.top), (REAL)Sc(9), pal.cardHover, Color(0, 0, 0, 0), 0.f);
            if (TeslaIsHot(TD_VOL, 10))
                TeslaFillRound(g, (REAL)vMid.left, (REAL)vMid.top, (REAL)(vMid.right - vMid.left), (REAL)(vMid.bottom - vMid.top), (REAL)Sc(9), pal.cardHover, Color(0, 0, 0, 0), 0.f);

            DrawTextC(g, L"-", pal.text, RectF((REAL)vMinus.left, (REAL)vMinus.top, (REAL)(vMinus.right - vMinus.left), (REAL)(vMinus.bottom - vMinus.top)), 13.f, true, StringAlignmentCenter);
            DrawTextC(g, L"+", pal.text, RectF((REAL)vPlus.left, (REAL)vPlus.top, (REAL)(vPlus.right - vPlus.left), (REAL)(vPlus.bottom - vPlus.top)), 13.f, true, StringAlignmentCenter);
            wchar_t vStr[16];
            if (g_volMute) wcscpy_s(vStr, L"MUTE");
            else if (g_volPct >= 0) swprintf_s(vStr, L"%d%%", g_volPct);
            else wcscpy_s(vStr, L"VOL");
            DrawTextC(g, vStr, g_volMute ? RGB(0xE8, 0x21, 0x27) : pal.text,
                      RectF((REAL)vMid.left, (REAL)vMid.top, (REAL)(vMid.right - vMid.left), (REAL)(vMid.bottom - vMid.top)),
                      8.6f, true, StringAlignmentCenter);
            TeslaAddHit(TD_VOL, -2, vMinus, L"Volume Down");
            TeslaAddHit(TD_VOL, 10, vMid, L"Toggle Mute");
            TeslaAddHit(TD_VOL, 2, vPlus, L"Volume Up");
        }

        // Center dock cluster: Pinned shortcuts (or top installed apps)
        int centerL = dx + Sc(12);
        int centerR = dockRc.right - rightClusterW - Sc(12);
        int centerW = centerR - centerL;
        if (centerW >= iconS) {
            int maxPins = imin(8, centerW / (iconS + Sc(8)));
            bool usePins = !g_pins.empty();
            int count = imin(maxPins, usePins ? (int)g_pins.size() : (int)g_apps.size());
            if (count > 0) {
                int totalW = count * iconS + (count - 1) * Sc(8);
                int cx0 = centerL + (centerW - totalW) / 2;
                for (int i = 0; i < count; ++i) {
                    RECT pr = { cx0 + i * (iconS + Sc(8)), iy, cx0 + i * (iconS + Sc(8)) + iconS, iy + iconS };
                    int kind = usePins ? TD_PIN : TD_APP;
                    bool hot = TeslaIsHot(kind, i);
                    TeslaFillRound(g, (REAL)pr.left, (REAL)pr.top, (REAL)iconS, (REAL)iconS, (REAL)Sc(12),
                                   hot ? pal.cardHover : pal.cardBg, hot ? pal.borderHi : Color(0, 0, 0, 0), 1.f);
                    HICON ic = usePins ? IconForPath(g_pins[(size_t)i].launch, true) : g_apps[(size_t)i].icon;
                    int px = Sc(24);
                    if (ic) DrawIconEx(mem, pr.left + (iconS - px) / 2, pr.top + (iconS - px) / 2, ic, px, px, 0, nullptr, DI_NORMAL);
                    else TeslaDrawVectorIcon(g, TI_APP, pal.muted, RectF((REAL)pr.left, (REAL)pr.top, (REAL)iconS, (REAL)iconS), (REAL)Sc(16));
                    TeslaAddHit(kind, i, pr, usePins ? g_pins[(size_t)i].launch : g_apps[(size_t)i].label);
                }
            }
        }
    }
}

static void TeslaDeckPaint(HDC mem, Graphics& g, int w, int h) {
    TeslaDeckPaintEx(mem, g, w, h, false);
}

static int TeslaDeckHitAt(int x, int y) {
    POINT pt = { x, y };
    for (int i = (int)g_teslaHits.size() - 1; i >= 0; --i) {
        if (PtInRect(&g_teslaHits[(size_t)i].rc, pt)) return i;
    }
    return -1;
}

static bool TeslaDeckMouseMove(HWND h, int x, int y) {
    if (!g_teslaDesk) return false;
    int hit = TeslaDeckHitAt(x, y);
    if (hit != g_teslaHot) {
        int old = g_teslaHot;
        g_teslaHot = hit;
        if (old >= 0 && old < (int)g_teslaHits.size()) InvalidateRect(h, &g_teslaHits[(size_t)old].rc, FALSE);
        if (hit >= 0 && hit < (int)g_teslaHits.size()) InvalidateRect(h, &g_teslaHits[(size_t)hit].rc, FALSE);
    }
    return hit >= 0;
}

static void TeslaDeckMouseLeave(HWND h) {
    if (g_teslaHot >= 0) {
        int old = g_teslaHot;
        g_teslaHot = -1;
        if (old < (int)g_teslaHits.size()) InvalidateRect(h, &g_teslaHits[(size_t)old].rc, FALSE);
    }
}

static void TeslaDeckSet(bool on, bool persist) {
    g_teslaDesk = on;
    if (on) {
        g_metroDesk = false;
        if (persist) RegSetDword(L"MetroDesk", 0);
        SampleCpu(); g_memPct = CurMemPct();
        if (g_drives.empty()) SampleDrives(true);
        if (g_ipAddr.empty()) SampleIp(true);
        PollIndicators(false);
        EnsureWeather(false);
        EnsureSmtc();
    } else {
        g_teslaHot = -1;
        g_teslaHits.clear();
    }
    if (persist) RegSetDword(L"TeslaDeck", on ? 1 : 0);
    if (g_desktop) { FreeWallCache(); InvalidateRect(g_desktop, nullptr, FALSE); }
}

static bool TeslaDeckClick(HWND h, int x, int y) {
    if (!g_teslaDesk) return false;
    int idx = TeslaDeckHitAt(x, y);
    if (idx < 0 || idx >= (int)g_teslaHits.size()) return false;
    const TeslaHit hit = g_teslaHits[(size_t)idx];
    switch (hit.kind) {
    case TD_SEARCH:
        OpenMenu(true);
        return true;
    case TD_TAB:
        g_teslaTab = imax(0, imin(2, hit.arg));
        g_teslaPage = 0;
        g_teslaHot = -1;
        InvalidateRect(h, nullptr, FALSE);
        return true;
    case TD_THEME_TOGGLE:
        g_themeMode = ShellIsLight() ? 0 : 1;
        RegSetDword(L"ThemeMode", (DWORD)g_themeMode);
        RefreshTheme();
        InvalidateRect(h, nullptr, FALSE);
        return true;
    case TD_VD:
        if (hit.arg >= 0 && hit.arg < g_vdCount) VdSwitch(hit.arg);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    case TD_QUICK_TOGGLE:
        if (hit.arg == 0) OpenMenu(true);
        else if (hit.arg == 1) { ToggleNightLight(); InvalidateRect(h, nullptr, FALSE); }
        else if (hit.arg == 2) { g_dnd = !g_dnd; RegSetDword(L"Dnd", g_dnd ? 1 : 0); InvalidateRect(h, nullptr, FALSE); }
        else if (hit.arg == 3) ShowSettings(0);
        else if (hit.arg == 4) ShowQuickSettings();
        else if (hit.arg == 5) LockWorkStation();
        return true;
    case TD_MEDIA:
        if (hit.arg == 0) MediaKey(VK_MEDIA_PREV_TRACK);
        else if (hit.arg == 1) MediaKey(VK_MEDIA_PLAY_PAUSE);
        else if (hit.arg == 2) MediaKey(VK_MEDIA_NEXT_TRACK);
        return true;
    case TD_WEATHER:
        EnsureWeather(true);
        ShowCalendar();
        return true;
    case TD_DRIVE:
        if (hit.arg >= 0 && hit.arg < (int)g_drives.size())
            LaunchFileManager(g_drives[(size_t)hit.arg].name + L"\\");
        return true;
    case TD_ACTION:
        if (hit.arg == 0) LaunchFileManager(L"");
        else if (hit.arg == 1) OpenTerminal();
        else if (hit.arg == 2) ShowLaunchpad();
        else if (hit.arg == 3) ShowMission();
        else if (hit.arg == 4) ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL);
        else if (hit.arg == 5) ToggleWidgetPanel();
        else if (hit.arg == 6) ShowZoneEditorAlone();
        else if (hit.arg == 7) TeslaDeckSet(false, true);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    case TD_APP:
        if (hit.arg >= 0 && hit.arg < (int)g_apps.size())
            ShellExecuteW(nullptr, L"open", g_apps[(size_t)hit.arg].target.c_str(), g_apps[(size_t)hit.arg].args.c_str(), nullptr, SW_SHOWNORMAL);
        return true;
    case TD_PIN:
        if (hit.arg >= 0 && hit.arg < (int)g_pins.size())
            ShellExecuteW(nullptr, L"open", g_pins[(size_t)hit.arg].launch.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return true;
    case TD_PAGE:
        g_teslaPage += (hit.arg < 0 ? -1 : 1);
        g_teslaHot = -1;
        InvalidateRect(h, nullptr, FALSE);
        return true;
    case TD_VOL:
        if (hit.arg == 0 || hit.arg == 10) VolToggleMute();
        else VolChange(hit.arg < 0 ? -5 : 5);
        PollIndicators(false);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    case TD_BRIGHT: {
        int cur = g_brPct >= 0 ? g_brPct : 70;
        int next = imax(10, imin(100, cur + (hit.arg < 0 ? -10 : 10)));
        g_brPct = next; g_brState = 1;
        BrightApply(next);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    case TD_DOCK_CMD:
        if (hit.arg == 0) ShowSettings(2);
        else if (hit.arg == 1) ShowLaunchpad();
        else if (hit.arg == 2) OpenMenu(true);
        else if (hit.arg == 3) ShowQuickSettings();
        return true;
    case TD_DESK_MENU: {
        POINT pt = { hit.rc.left, hit.rc.bottom };
        ClientToScreen(h, &pt);
        DesktopMenu(h, pt);
        return true;
    }
    }
    return false;
}

static bool TeslaDeckRightClick(HWND h, POINT clientPt, POINT screenPt) {
    if (!g_teslaDesk) return false;
    int idx = TeslaDeckHitAt(clientPt.x, clientPt.y);
    if (idx < 0) return false;
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (g_teslaTab == 0 ? MF_CHECKED : 0), 1, L"Open Deck Overview");
    AppendMenuW(m, MF_STRING | (g_teslaTab == 1 ? MF_CHECKED : 0), 2, L"Apps Deck");
    AppendMenuW(m, MF_STRING | (g_teslaTab == 2 ? MF_CHECKED : 0), 3, L"System & Display Controls");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (!ShellIsLight() ? MF_CHECKED : 0), 4, L"Tesla Night Mode (Dark)");
    AppendMenuW(m, MF_STRING | (ShellIsLight() ? MF_CHECKED : 0), 5, L"Tesla Day Mode (Light)");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 7, L"Switch back to Standard Desktop");
    AppendMenuW(m, MF_STRING, 8, L"Desktop Menu...");
    SetForegroundWindow(h);
    int cmd = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, h, nullptr);
    DestroyMenu(m);
    if (cmd >= 1 && cmd <= 3) { g_teslaTab = cmd - 1; g_teslaPage = 0; InvalidateRect(h, nullptr, FALSE); }
    else if (cmd == 4) { g_themeMode = 0; RegSetDword(L"ThemeMode", 0); RefreshTheme(); }
    else if (cmd == 5) { g_themeMode = 1; RegSetDword(L"ThemeMode", 1); RefreshTheme(); }
    else if (cmd == 7) TeslaDeckSet(false, true);
    else if (cmd == 8) DesktopMenu(h, screenPt);
    return true;
}

static void TeslaDeckHandleCmd(const std::wstring& arg) {
    std::wstring v = Lower(Trim(arg));
    if (v == L"on" || v == L"1") TeslaDeckSet(true, true);
    else if (v == L"off" || v == L"0") TeslaDeckSet(false, true);
    else if (v == L"dark" || v == L"night") { g_themeMode = 0; RegSetDword(L"ThemeMode", 0); TeslaDeckSet(true, true); RefreshTheme(); }
    else if (v == L"light" || v == L"day") { g_themeMode = 1; RegSetDword(L"ThemeMode", 1); TeslaDeckSet(true, true); RefreshTheme(); }
    else if (v == L"overview" || v == L"deck") { g_teslaTab = 0; TeslaDeckSet(true, true); }
    else if (v == L"apps") { g_teslaTab = 1; TeslaDeckSet(true, true); }
    else if (v == L"controls" || v == L"sys") { g_teslaTab = 2; TeslaDeckSet(true, true); }
    else TeslaDeckSet(!g_teslaDesk, true);
    TipShow(L"Tesla Open Deck",
            g_teslaDesk ? L"Tesla Open Deck desktop dashboard is ON. Use :tesla off, :tesla dark|light, or right-click Desktop -> Desktop style."
                        : L"Tesla Open Deck desktop dashboard turned off.",
            0, false, nullptr, 0, nullptr);
}
