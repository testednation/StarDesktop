#pragma once
// ---- 4.68.0 Category 1: Per-App Volume Mixer (:mixer), Procedural Live Wallpapers (:livewall),
//                         Screen Draw / Presentation Pen (:draw), Cursor Magnifier Loupe (:zoom)

// ============================================================================
// 1.1 Per-App Volume Mixer (Core Audio IAudioSessionManager2)
// ============================================================================
struct MixerAudioSession {
    DWORD pid = 0;
    std::wstring name;
    int volPct = 100;
    bool muted = false;
    bool isSystem = false;
};

static std::vector<MixerAudioSession> AppMixerEnum() {
    std::vector<MixerAudioSession> out;
    IMMDeviceEnumerator* en = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en)) || !en) return out;
    IMMDevice* dev = nullptr;
    if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eMultimedia, &dev)) && dev) {
        IAudioSessionManager2* mgr = nullptr;
        if (SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr)) && mgr) {
            IAudioSessionEnumerator* se = nullptr;
            if (SUCCEEDED(mgr->GetSessionEnumerator(&se)) && se) {
                int count = 0; se->GetCount(&count);
                std::map<DWORD, size_t> byPid;
                for (int i = 0; i < count; ++i) {
                    IAudioSessionControl* sc = nullptr;
                    if (FAILED(se->GetSession(i, &sc)) || !sc) continue;
                    IAudioSessionControl2* sc2 = nullptr;
                    if (SUCCEEDED(sc->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&sc2)) && sc2) {
                        DWORD pid = 0; sc2->GetProcessId(&pid);
                        bool isSys = (sc2->IsSystemSoundsSession() == S_OK);
                        ISimpleAudioVolume* sav = nullptr;
                        if (SUCCEEDED(sc->QueryInterface(__uuidof(ISimpleAudioVolume), (void**)&sav)) && sav) {
                            float vf = 1.0f; BOOL mu = FALSE;
                            sav->GetMasterVolume(&vf);
                            sav->GetMute(&mu);
                            MixerAudioSession s;
                            s.pid = pid;
                            s.volPct = imax(0, imin(100, (int)(vf * 100.0f + 0.5f)));
                            s.muted = (mu != FALSE);
                            s.isSystem = isSys;
                            if (isSys) {
                                s.name = L"System Sounds";
                            } else if (pid) {
                                HANDLE pr = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                                if (pr) {
                                    wchar_t pbuf[MAX_PATH] = {}; DWORD pn = MAX_PATH;
                                    if (QueryFullProcessImageNameW(pr, 0, pbuf, &pn)) {
                                        s.name = FileNameOf(pbuf);
                                        size_t dot = s.name.rfind(L'.');
                                        if (dot != std::wstring::npos && Lower(s.name.substr(dot)) == L".exe") s.name.resize(dot);
                                    }
                                    CloseHandle(pr);
                                }
                                if (s.name.empty()) {
                                    LPWSTR dn = nullptr;
                                    if (SUCCEEDED(sc->GetDisplayName(&dn)) && dn) {
                                        if (dn[0] && dn[0] != L'@') s.name = dn;
                                        CoTaskMemFree(dn);
                                    }
                                }
                                if (s.name.empty()) s.name = L"PID " + std::to_wstring(pid);
                            }
                            if (!s.name.empty() && byPid.find(pid) == byPid.end()) {
                                byPid[pid] = out.size();
                                out.push_back(std::move(s));
                            }
                            sav->Release();
                        }
                        sc2->Release();
                    }
                    sc->Release();
                }
                se->Release();
            }
            mgr->Release();
        }
        dev->Release();
    }
    en->Release();
    return out;
}

static bool AppMixerSet(DWORD pid, int volPct, int muteMode /* -1=keep, 0=unmute, 1=mute, 2=toggle */) {
    bool changed = false;
    IMMDeviceEnumerator* en = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en)) || !en) return false;
    IMMDevice* dev = nullptr;
    if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eMultimedia, &dev)) && dev) {
        IAudioSessionManager2* mgr = nullptr;
        if (SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr)) && mgr) {
            IAudioSessionEnumerator* se = nullptr;
            if (SUCCEEDED(mgr->GetSessionEnumerator(&se)) && se) {
                int count = 0; se->GetCount(&count);
                for (int i = 0; i < count; ++i) {
                    IAudioSessionControl* sc = nullptr;
                    if (FAILED(se->GetSession(i, &sc)) || !sc) continue;
                    IAudioSessionControl2* sc2 = nullptr;
                    if (SUCCEEDED(sc->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&sc2)) && sc2) {
                        DWORD spid = 0; sc2->GetProcessId(&spid);
                        if (spid == pid) {
                            ISimpleAudioVolume* sav = nullptr;
                            if (SUCCEEDED(sc->QueryInterface(__uuidof(ISimpleAudioVolume), (void**)&sav)) && sav) {
                                if (volPct >= 0) {
                                    float f = (float)imax(0, imin(100, volPct)) / 100.0f;
                                    sav->SetMasterVolume(f, nullptr);
                                    changed = true;
                                }
                                if (muteMode >= 0) {
                                    BOOL cur = FALSE; sav->GetMute(&cur);
                                    BOOL nv = (muteMode == 2) ? !cur : (muteMode != 0);
                                    sav->SetMute(nv, nullptr);
                                    changed = true;
                                }
                                sav->Release();
                            }
                        }
                        sc2->Release();
                    }
                    sc->Release();
                }
                se->Release();
            }
            mgr->Release();
        }
        dev->Release();
    }
    en->Release();
    return changed;
}

static const wchar_t* CLS_APPMIXER = L"StarDesktopAppMixer";
static HWND g_mixerWnd = nullptr;
static std::vector<MixerAudioSession> g_mixerItems;
static int g_mixerDrag = -1;

static LRESULT CALLBACK AppMixerProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto sliderRect = [&](int idx, int cw) -> RECT {
        int y = 48 + idx * 46 + 22;
        return { 46, y, cw - 52, y + 14 };
    };
    auto muteRect = [&](int idx) -> RECT {
        int y = 48 + idx * 46 + 10;
        return { 12, y, 38, y + 26 };
    };
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) { g_mixerDrag = -1; DestroyWindow(h); g_mixerWnd = nullptr; }
        return 0;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { DestroyWindow(h); g_mixerWnd = nullptr; return 0; }
        break;
    case WM_LBUTTONDOWN: {
        int mx = (short)LOWORD(l), my = (short)HIWORD(l);
        RECT rc; GetClientRect(h, &rc);
        for (int i = 0; i < (int)g_mixerItems.size(); ++i) {
            RECT mr = muteRect(i);
            if (mx >= mr.left && mx <= mr.right && my >= mr.top && my <= mr.bottom) {
                AppMixerSet(g_mixerItems[i].pid, -1, 2);
                g_mixerItems[i].muted = !g_mixerItems[i].muted;
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            RECT sr = sliderRect(i, rc.right);
            if (mx >= sr.left - 6 && mx <= sr.right + 6 && my >= sr.top - 8 && my <= sr.bottom + 8) {
                g_mixerDrag = i; SetCapture(h);
                int pct = imax(0, imin(100, (mx - sr.left) * 100 / imax(1, sr.right - sr.left)));
                g_mixerItems[i].volPct = pct;
                AppMixerSet(g_mixerItems[i].pid, pct, 0);
                g_mixerItems[i].muted = false;
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
        }
        return 0; }
    case WM_MOUSEMOVE:
        if (g_mixerDrag >= 0 && g_mixerDrag < (int)g_mixerItems.size() && (w & MK_LBUTTON)) {
            int mx = (short)LOWORD(l); RECT rc; GetClientRect(h, &rc);
            RECT sr = sliderRect(g_mixerDrag, rc.right);
            int pct = imax(0, imin(100, (mx - sr.left) * 100 / imax(1, sr.right - sr.left)));
            if (pct != g_mixerItems[g_mixerDrag].volPct) {
                g_mixerItems[g_mixerDrag].volPct = pct;
                AppMixerSet(g_mixerItems[g_mixerDrag].pid, pct, -1);
                InvalidateRect(h, nullptr, FALSE);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (g_mixerDrag >= 0) { g_mixerDrag = -1; ReleaseCapture(); }
        return 0;
    case WM_MOUSEWHEEL: {
        POINT pt = { (short)LOWORD(l), (short)HIWORD(l) }; ScreenToClient(h, &pt);
        int delta = (GET_WHEEL_DELTA_WPARAM(w) > 0) ? 5 : -5;
        int idx = (pt.y - 48) / 46;
        if (idx >= 0 && idx < (int)g_mixerItems.size()) {
            int pct = imax(0, imin(100, g_mixerItems[idx].volPct + delta));
            g_mixerItems[idx].volPct = pct;
            AppMixerSet(g_mixerItems[idx].pid, pct, -1);
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0; }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        {
            Graphics g(mem); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
            FillRectC(g, C_PANEL, 0, 0, rc.right, rc.bottom);
            FillRectC(g, C_ACCENT, 0, 0, rc.right, 3);
            Pen bp(ToColor(C_BORDER), 1.f); g.DrawRectangle(&bp, 0, 0, rc.right - 1, rc.bottom - 1);
            DrawTextC(g, L"Per-App Volume Mixer", C_TEXT, RectF(14.f, 10.f, (REAL)rc.right - 28.f, 22.f), 11.f, true);
            DrawTextC(g, L"Drag sliders, wheel to adjust, click speaker to mute  (Esc closes)", C_MUTED, RectF(14.f, 29.f, (REAL)rc.right - 28.f, 15.f), 8.f);
            if (g_mixerItems.empty()) {
                DrawTextC(g, L"No active audio sessions detected.", C_MUTED, RectF(14.f, 64.f, (REAL)rc.right - 28.f, 24.f), 9.5f);
            } else {
                for (int i = 0; i < (int)g_mixerItems.size(); ++i) {
                    const auto& it = g_mixerItems[i];
                    int ry = 48 + i * 46;
                    RECT mr = muteRect(i);
                    FillRectC(g, it.muted ? RGB(150, 45, 45) : C_CONTROL, mr.left, mr.top, mr.right - mr.left, mr.bottom - mr.top);
                    DrawTextC(g, it.muted ? L"\uE74F" : L"\uE767", it.muted ? RGB(255, 220, 220) : C_TEXT,
                              RectF((REAL)mr.left, (REAL)mr.top, (REAL)(mr.right - mr.left), (REAL)(mr.bottom - mr.top)),
                              10.f, false, StringAlignmentCenter, false, L"Segoe MDL2 Assets");
                    DrawTextC(g, it.name, C_TEXT, RectF(46.f, (REAL)(ry + 2), (REAL)rc.right - 104.f, 18.f), 9.5f, true);
                    DrawTextC(g, std::to_wstring(it.volPct) + L"%", C_MUTED, RectF((REAL)(rc.right - 48), (REAL)(ry + 18), 40.f, 18.f), 9.f, false, StringAlignmentFar);
                    RECT sr = sliderRect(i, rc.right);
                    int sw = sr.right - sr.left;
                    int fillW = sw * it.volPct / 100;
                    FillRectC(g, C_CONTROL, sr.left, sr.top + 4, sw, 6);
                    FillRectC(g, it.muted ? C_MUTED : C_ACCENT, sr.left, sr.top + 4, fillW, 6);
                    SolidBrush kb(ToColor(RGB(245, 248, 252)));
                    g.FillEllipse(&kb, sr.left + fillW - 6, sr.top + 1, 12, 12);
                }
            }
        }
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps); return 0; }
    }
    return DefWindowProcW(h, m, w, l);
}

static void ShowAppMixer() {
    if (g_mixerWnd && IsWindow(g_mixerWnd)) { DestroyWindow(g_mixerWnd); g_mixerWnd = nullptr; return; }
    g_mixerItems = AppMixerEnum();
    WNDCLASSEXW wc = { sizeof(wc), 0, AppMixerProc, 0, 0, g_inst, nullptr, LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, CLS_APPMIXER, nullptr };
    RegisterClassExW(&wc);
    int w = 360, h = 62 + imax(1, (int)g_mixerItems.size()) * 46;
    if (h > g_scrH - 120) h = g_scrH - 120;
    int x = g_scrW - w - 16, y = g_barTop ? (TASKBAR_H + 10) : (g_scrH - TASKBAR_H - h - 10);
    g_mixerWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_APPMIXER, L"Volume Mixer", WS_POPUP | WS_VISIBLE,
                                 x, y, w, h, nullptr, nullptr, g_inst, nullptr);
    if (g_mixerWnd) { DWORD pref = 2; DwmSetWindowAttribute(g_mixerWnd, 33, &pref, sizeof(pref)); ForceForeground(g_mixerWnd); }
}

// ============================================================================
// 1.2 Procedural Live Wallpapers (:livewall [off|stars|matrix|aurora|bokeh])
// ============================================================================
static int g_liveWallMode = 0; // 0=Off, 1=Starfield, 2=Matrix, 3=Aurora, 4=Bokeh
static DWORD g_liveWallTick = 0;

static const wchar_t* LiveWallModeName(int m) {
    static const wchar_t* kN[] = { L"Off", L"Starfield", L"Matrix Rain", L"Aurora Waves", L"Floating Bokeh" };
    return (m >= 0 && m <= 4) ? kN[m] : L"Off";
}

static int LiveWallParseMode(const std::wstring& s) {
    std::wstring lo = Lower(Trim(s));
    if (lo == L"off" || lo == L"0" || lo == L"none") return 0;
    if (lo == L"stars" || lo == L"starfield" || lo == L"1") return 1;
    if (lo == L"matrix" || lo == L"rain" || lo == L"2") return 2;
    if (lo == L"aurora" || lo == L"waves" || lo == L"3") return 3;
    if (lo == L"bokeh" || lo == L"glow" || lo == L"4") return 4;
    return -1;
}

static bool LiveWallShouldPause() {
    SYSTEM_POWER_STATUS sps = {};
    if (GetSystemPowerStatus(&sps) && sps.ACLineStatus == 0 && sps.BatteryLifePercent <= 25) return true;
    HWND fg = GetForegroundWindow();
    if (fg && fg != g_desktop && fg != g_taskbar && IsWindowVisible(fg) && !IsIconic(fg)) {
        RECT r = {};
        if (GetWindowRect(fg, &r) && (r.right - r.left) >= g_scrW - 2 && (r.bottom - r.top) >= g_scrH - 2) return true;
    }
    return false;
}

static void LiveWallSetMode(int mode) {
    g_liveWallMode = imax(0, imin(4, mode));
    RegSetDword(L"LiveWallMode", (DWORD)g_liveWallMode);
    if (g_desktop) {
        if (g_liveWallMode > 0) SetTimer(g_desktop, 27, 45, nullptr);
        else KillTimer(g_desktop, 27);
        InvalidateRect(g_desktop, nullptr, FALSE);
    }
}

static void LiveWallPaint(Graphics& g, int w, int h) {
    if (g_liveWallMode <= 0 || w <= 0 || h <= 0) return;
    double t = (double)g_liveWallTick * 0.045;
    if (g_liveWallMode == 1) { // Starfield
        LinearGradientBrush bg(Point(0, 0), Point(0, h), Color(255, 6, 10, 22), Color(255, 14, 22, 46));
        g.FillRectangle(&bg, 0, 0, w, h);
        for (int i = 0; i < 95; ++i) {
            uint32_t seed = (uint32_t)(i * 2654435761u + 17u);
            double fx = (double)(seed & 0xFFFF) / 65535.0;
            double fy = (double)((seed >> 16) & 0xFFFF) / 65535.0;
            double spd = 0.015 + (i % 5) * 0.012;
            double x = fmod(fx + t * spd, 1.0) * w;
            double y = fy * h;
            double tw = 0.55 + 0.45 * sin(t * 2.5 + i);
            BYTE al = (BYTE)(90 + tw * 165);
            int sz = (i % 7 == 0) ? 3 : ((i % 3 == 0) ? 2 : 1);
            SolidBrush sb(Color(al, 220, 235, 255));
            g.FillEllipse(&sb, (REAL)x, (REAL)y, (REAL)sz, (REAL)sz);
        }
    } else if (g_liveWallMode == 2) { // Matrix Rain
        SolidBrush bg(Color(235, 4, 12, 8)); g.FillRectangle(&bg, 0, 0, w, h);
        int cols = imax(16, w / 36);
        for (int c = 0; c < cols; ++c) {
            uint32_t sd = (uint32_t)(c * 1103515245u + 12345u);
            double spd = 120.0 + (sd % 180);
            int headY = (int)fmod(t * spd + (sd % h), (double)(h + 260)) - 130;
            int x = c * (w / cols) + 8;
            for (int k = 0; k < 12; ++k) {
                int y = headY - k * 18;
                if (y < -20 || y > h) continue;
                BYTE al = (BYTE)imax(20, 240 - k * 20);
                wchar_t ch[2] = { (wchar_t)(L'0' + ((sd + k * 7 + (g_liveWallTick / 4)) % 42)), 0 };
                COLORREF col = (k == 0) ? RGB(215, 255, 225) : RGB(36, 220, 96);
                SolidBrush tb(Color(al, GetRValue(col), GetGValue(col), GetBValue(col)));
                FontFamily ff(L"Consolas"); Font fnt(&ff, 12.f, FontStyleBold, UnitPoint);
                g.DrawString(ch, 1, &fnt, PointF((REAL)x, (REAL)y), &tb);
            }
        }
    } else if (g_liveWallMode == 3) { // Aurora Waves
        LinearGradientBrush bg(Point(0, 0), Point(0, h), Color(255, 7, 14, 28), Color(255, 16, 12, 34));
        g.FillRectangle(&bg, 0, 0, w, h);
        static const Color cols[3] = { Color(70, 40, 230, 175), Color(65, 80, 150, 255), Color(60, 190, 95, 245) };
        for (int b = 0; b < 3; ++b) {
            GraphicsPath path;
            REAL baseY = (REAL)h * (0.28f + 0.16f * (REAL)b);
            path.StartFigure();
            std::vector<PointF> pts;
            for (int i = 0; i <= 16; ++i) {
                REAL px = (REAL)(i * w) / 16.f;
                REAL py = baseY + (REAL)(sin(t * (0.7 + b * 0.25) + i * 0.55 + b * 1.4) * (48.0 + b * 18.0));
                pts.push_back(PointF(px, py));
            }
            for (int i = 16; i >= 0; --i) {
                REAL px = (REAL)(i * w) / 16.f;
                REAL py = baseY + 130.f + (REAL)(cos(t * (0.6 + b * 0.2) + i * 0.45 + b) * 35.0);
                pts.push_back(PointF(px, py));
            }
            path.AddClosedCurve(pts.data(), (INT)pts.size());
            SolidBrush ab(cols[b]);
            g.FillPath(&ab, &path);
        }
    } else if (g_liveWallMode == 4) { // Floating Bokeh over wallpaper
        for (int i = 0; i < 24; ++i) {
            uint32_t sd = (uint32_t)(i * 747796405u + 2891336453u);
            double rad = 32.0 + (sd % 90);
            double x = fmod((double)(sd % (uint32_t)w) + sin(t * 0.35 + i) * 70.0 + w, (double)w);
            double y = fmod((double)((sd >> 8) % (uint32_t)h) - t * (12.0 + (i % 5) * 5.0) + h * 100.0, (double)h);
            BYTE r = (BYTE)(110 + (i * 37) % 140), gr = (BYTE)(140 + (i * 53) % 110), bl = (BYTE)(190 + (i * 29) % 65);
            SolidBrush sb(Color(38, r, gr, bl));
            g.FillEllipse(&sb, (REAL)(x - rad), (REAL)(y - rad), (REAL)(rad * 2.0), (REAL)(rad * 2.0));
        }
    }
}

// ============================================================================
// 1.3 Screen Draw / Presentation Pen (:draw)
// ============================================================================
struct DrawStroke {
    int tool = 1; // 1=pen, 2=highlighter, 3=arrow, 4=rect
    COLORREF col = RGB(255, 65, 65);
    float width = 3.5f;
    std::vector<POINT> pts;
};
static const wchar_t* CLS_DRAWOVER = L"StarDesktopDrawOverlay";
static HWND g_drawWnd = nullptr;
static HBITMAP g_drawBg = nullptr;
static std::vector<DrawStroke> g_drawStrokes;
static bool g_drawing = false;
static int g_drawTool = 1;
static COLORREF g_drawCol = RGB(255, 65, 65);

static void DrawRenderToDc(HDC dst, int w, int h, bool withHud) {
    if (g_drawBg) {
        HDC bdc = CreateCompatibleDC(dst);
        HGDIOBJ ob = SelectObject(bdc, g_drawBg);
        BitBlt(dst, 0, 0, w, h, bdc, 0, 0, SRCCOPY);
        SelectObject(bdc, ob); DeleteDC(bdc);
    }
    Graphics g(dst); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    for (const auto& s : g_drawStrokes) {
        if (s.pts.size() < 2) continue;
        BYTE alpha = (s.tool == 2) ? 110 : 245;
        float pw = (s.tool == 2) ? 18.f : s.width;
        Pen pen(Color(alpha, GetRValue(s.col), GetGValue(s.col), GetBValue(s.col)), pw);
        pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound); pen.SetLineJoin(LineJoinRound);
        if (s.tool == 1 || s.tool == 2) {
            std::vector<Point> gpts; gpts.reserve(s.pts.size());
            for (const auto& p : s.pts) gpts.push_back(Point(p.x, p.y));
            g.DrawLines(&pen, gpts.data(), (INT)gpts.size());
        } else if (s.tool == 3) {
            POINT a = s.pts.front(), b = s.pts.back();
            g.DrawLine(&pen, (INT)a.x, (INT)a.y, (INT)b.x, (INT)b.y);
            double ang = atan2((double)(b.y - a.y), (double)(b.x - a.x));
            double hl = 18.0;
            g.DrawLine(&pen, (REAL)b.x, (REAL)b.y, (REAL)(b.x - hl * cos(ang - 0.5)), (REAL)(b.y - hl * sin(ang - 0.5)));
            g.DrawLine(&pen, (REAL)b.x, (REAL)b.y, (REAL)(b.x - hl * cos(ang + 0.5)), (REAL)(b.y - hl * sin(ang + 0.5)));
        } else if (s.tool == 4) {
            POINT a = s.pts.front(), b = s.pts.back();
            int rx = imin(a.x, b.x), ry = imin(a.y, b.y), rw = abs(b.x - a.x), rh = abs(b.y - a.y);
            g.DrawRectangle(&pen, rx, ry, rw, rh);
        }
    }
    if (withHud) {
        int hw = 540, hh = 34, hx = (w - hw) / 2, hy = 14;
        GraphicsPath hp; RoundRectPath(hp, (REAL)hx, (REAL)hy, (REAL)hw, (REAL)hh, 10.f);
        SolidBrush hb(Color(215, 18, 22, 30)); g.FillPath(&hb, &hp);
        Pen hp2(Color(120, 255, 255, 255), 1.f); g.DrawPath(&hp2, &hp);
        static const wchar_t* tn[] = { L"", L"Pen", L"Highlighter", L"Arrow", L"Rect" };
        std::wstring hud = std::wstring(L"[1-4] ") + tn[g_drawTool] + L"   |  [R/G/B/Y/W] Color  |  [Z] Undo  [C] Clear  [S] Save PNG  [Esc] Exit";
        DrawTextC(g, hud, RGB(238, 242, 250), RectF((REAL)hx + 8.f, (REAL)hy, (REAL)hw - 34.f, (REAL)hh), 8.5f, true, StringAlignmentCenter);
        SolidBrush cb(ToColor(g_drawCol)); g.FillEllipse(&cb, hx + hw - 24, hy + 9, 16, 16);
    }
}

static LRESULT CALLBACK DrawOverProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_LBUTTONDOWN: {
        g_drawing = true; SetCapture(h);
        DrawStroke s; s.tool = g_drawTool; s.col = g_drawCol; s.width = 3.5f;
        POINT pt = { (short)LOWORD(l), (short)HIWORD(l) };
        s.pts.push_back(pt); s.pts.push_back(pt);
        g_drawStrokes.push_back(std::move(s));
        InvalidateRect(h, nullptr, FALSE);
        return 0; }
    case WM_MOUSEMOVE:
        if (g_drawing && !g_drawStrokes.empty() && (w & MK_LBUTTON)) {
            POINT pt = { (short)LOWORD(l), (short)HIWORD(l) };
            auto& s = g_drawStrokes.back();
            if (s.tool == 1 || s.tool == 2) s.pts.push_back(pt);
            else s.pts.back() = pt;
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (g_drawing) { g_drawing = false; ReleaseCapture(); }
        return 0;
    case WM_RBUTTONUP:
        DestroyWindow(h); return 0;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { DestroyWindow(h); return 0; }
        if (w >= '1' && w <= '4') { g_drawTool = (int)(w - '0'); InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == 'R') { g_drawCol = RGB(255, 65, 65); InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == 'G') { g_drawCol = RGB(60, 225, 115); InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == 'B') { g_drawCol = RGB(65, 165, 255); InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == 'Y') { g_drawCol = RGB(255, 220, 50); InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == 'W') { g_drawCol = RGB(248, 250, 255); InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == 'Z') { if (!g_drawStrokes.empty()) g_drawStrokes.pop_back(); InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == 'C') { g_drawStrokes.clear(); InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == 'S') {
            RECT rc; GetClientRect(h, &rc);
            HDC sdc = GetDC(nullptr), mdc = CreateCompatibleDC(sdc);
            HBITMAP bmp = CreateCompatibleBitmap(sdc, rc.right, rc.bottom);
            HGDIOBJ ob = SelectObject(mdc, bmp);
            DrawRenderToDc(mdc, rc.right, rc.bottom, false);
            SelectObject(mdc, ob);
            std::wstring dst = HomeDirW() + L"\\Desktop\\StarDesktop-Draw-" + std::to_wstring(GetTickCount64() % 100000) + L".png";
            Bitmap* gb = WrapHBitmap(bmp);
            bool ok = gb ? SavePng(gb, dst) : false;
            delete gb; DeleteObject(bmp); DeleteDC(mdc); ReleaseDC(nullptr, sdc);
            DestroyWindow(h);
            TipShow(ok ? L"Annotated screenshot saved" : L"Save failed", ok ? dst : L"Could not write PNG.", 0, false, nullptr, 0, nullptr);
            return 0;
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        DrawRenderToDc(mem, rc.right, rc.bottom, true);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps); return 0; }
    case WM_NCDESTROY:
        if (g_drawBg) { DeleteObject(g_drawBg); g_drawBg = nullptr; }
        g_drawStrokes.clear(); g_drawing = false; g_drawWnd = nullptr;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void StartScreenDraw() {
    if (g_drawWnd && IsWindow(g_drawWnd)) { DestroyWindow(g_drawWnd); return; }
    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN), vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    HDC sdc = GetDC(nullptr), mdc = CreateCompatibleDC(sdc);
    g_drawBg = CreateCompatibleBitmap(sdc, vw, vh);
    HGDIOBJ ob = SelectObject(mdc, g_drawBg);
    BitBlt(mdc, 0, 0, vw, vh, sdc, vx, vy, SRCCOPY);
    SelectObject(mdc, ob); DeleteDC(mdc); ReleaseDC(nullptr, sdc);
    g_drawStrokes.clear();
    WNDCLASSEXW wc = { sizeof(wc), 0, DrawOverProc, 0, 0, g_inst, nullptr, LoadCursorW(nullptr, IDC_CROSS), nullptr, nullptr, CLS_DRAWOVER, nullptr };
    RegisterClassExW(&wc);
    g_drawWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_DRAWOVER, L"Screen Draw", WS_POPUP | WS_VISIBLE,
                                vx, vy, vw, vh, nullptr, nullptr, g_inst, nullptr);
    if (g_drawWnd) ForceForeground(g_drawWnd);
}

// ============================================================================
// 1.4 Cursor Magnifier Loupe (:zoom)
// ============================================================================
static const wchar_t* CLS_ZOOMLOUPE = L"StarDesktopZoomLoupe";
static HWND g_zoomWnd = nullptr;
static int g_zoomFactor = 4; // 2, 4, 6, 8
static bool g_zoomFrozen = false;
static POINT g_zoomPt = { 0, 0 };

static LRESULT CALLBACK ZoomLoupeProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_TIMER:
        if (w == 1) {
            if (!g_zoomFrozen) {
                POINT p; GetCursorPos(&p);
                int lw = 220, lh = 250;
                int nx = p.x + 24, ny = p.y + 24;
                if (nx + lw > g_scrW) nx = p.x - lw - 24;
                if (ny + lh > g_scrH) ny = p.y - lh - 24;
                if (p.x != g_zoomPt.x || p.y != g_zoomPt.y) {
                    g_zoomPt = p;
                    RECT cur = {}; GetWindowRect(h, &cur);
                    if (cur.left != nx || cur.top != ny || cur.right - cur.left != lw || cur.bottom - cur.top != lh)
                        SetWindowPos(h, HWND_TOPMOST, nx, ny, lw, lh, SWP_NOACTIVATE);
                }
                InvalidateRect(h, nullptr, FALSE);
            }
        }
        return 0;
    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(w) > 0 ? 2 : -2;
        g_zoomFactor = imax(2, imin(8, g_zoomFactor + d));
        InvalidateRect(h, nullptr, FALSE);
        return 0; }
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { DestroyWindow(h); return 0; }
        if (w == VK_SPACE) { g_zoomFrozen = !g_zoomFrozen; InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == VK_OEM_PLUS || w == VK_ADD) { g_zoomFactor = imin(8, g_zoomFactor + 2); return 0; }
        if (w == VK_OEM_MINUS || w == VK_SUBTRACT) { g_zoomFactor = imax(2, g_zoomFactor - 2); return 0; }
        return 0;
    case WM_RBUTTONUP: DestroyWindow(h); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        int viewH = rc.bottom - 34;
        int srcW = imax(8, rc.right / g_zoomFactor), srcH = imax(8, viewH / g_zoomFactor);
        HDC sdc = GetDC(nullptr);
        SetStretchBltMode(mem, COLORONCOLOR);
        StretchBlt(mem, 0, 0, rc.right, viewH, sdc, g_zoomPt.x - srcW / 2, g_zoomPt.y - srcH / 2, srcW, srcH, SRCCOPY);
        COLORREF px = GetPixel(sdc, g_zoomPt.x, g_zoomPt.y);
        ReleaseDC(nullptr, sdc);
        {
            Graphics g(mem); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
            Pen cp(Color(190, 255, 80, 80), 1.f);
            g.DrawLine(&cp, rc.right / 2 - 10, viewH / 2, rc.right / 2 + 10, viewH / 2);
            g.DrawLine(&cp, rc.right / 2, viewH / 2 - 10, rc.right / 2, viewH / 2 + 10);
            FillRectC(g, C_PANEL, 0, viewH, rc.right, 34);
            Pen bp(ToColor(C_ACCENT), 2.f); g.DrawRectangle(&bp, 1, 1, rc.right - 2, rc.bottom - 2);
            wchar_t info[96];
            swprintf_s(info, L"%dx  (%d,%d)  #%02X%02X%02X%s", g_zoomFactor, g_zoomPt.x, g_zoomPt.y,
                       GetRValue(px), GetGValue(px), GetBValue(px), g_zoomFrozen ? L"  [FROZEN]" : L"");
            DrawTextC(g, info, C_TEXT, RectF(8.f, (REAL)(viewH + 3), (REAL)rc.right - 16.f, 15.f), 8.5f, true);
            DrawTextC(g, L"Wheel/+/- zoom · Space freeze · Esc close", C_MUTED, RectF(8.f, (REAL)(viewH + 18), (REAL)rc.right - 16.f, 14.f), 7.5f);
        }
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps); return 0; }
    case WM_NCDESTROY: KillTimer(h, 1); g_zoomWnd = nullptr; g_zoomFrozen = false; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void ToggleZoomLoupe() {
    if (g_zoomWnd && IsWindow(g_zoomWnd)) { DestroyWindow(g_zoomWnd); return; }
    g_zoomFrozen = false; GetCursorPos(&g_zoomPt);
    WNDCLASSEXW wc = { sizeof(wc), 0, ZoomLoupeProc, 0, 0, g_inst, nullptr, LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, CLS_ZOOMLOUPE, nullptr };
    RegisterClassExW(&wc);
    g_zoomWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_ZOOMLOUPE, L"Zoom Loupe", WS_POPUP | WS_VISIBLE,
                                g_zoomPt.x + 24, g_zoomPt.y + 24, 220, 250, nullptr, nullptr, g_inst, nullptr);
    if (g_zoomWnd) { SetTimer(g_zoomWnd, 1, 33, nullptr); ForceForeground(g_zoomWnd); }
}
