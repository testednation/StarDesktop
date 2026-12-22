#pragma once
// ---- 4.72.0: macOS-Style Smooth Virtual Desktops (Spaces)
//      1. Per-desktop wallpaper kind/color/gradient/live-wallpaper, icon visibility, widget panel & fence page helpers
//      2. 60 FPS Cubic Ease-Out Horizontal Slide Transition Overlay (CLS_VDSLIDE) with macOS dark gutter
//      3. Translucent Floating Glass Space Indicator Pill HUD (CLS_VDHUD) with auto-fade
//      4. Smooth trackpad/wheel gesture debouncer & Space Add/Close helpers

static const wchar_t* CLS_VDSLIDE = L"StarDesktopVdSlide";
static const wchar_t* CLS_VDHUD   = L"StarDesktopVdHud";

static bool g_vdSlideAnim = true;           // smooth macOS horizontal slide animation (registry: VdSlideAnim)
static bool g_vdHudOn     = true;           // floating glass Space indicator pill HUD (registry: VdHud)
static bool g_deskHideIcons = false;        // effective per-desktop icon hiding flag
static ULONGLONG g_vdGestureTick = 0;       // 260 ms trackpad/hwheel debounce so 3-finger swipes move 1 Space at a time

// ---- Per-desktop registry helpers (all backward-compatible with 4.29-4.38 globals)
static int VdWallKindRaw(int i) { return (int)RegGetDword((L"VdWallKind" + std::to_wstring(i)).c_str(), (DWORD)-1); }
static COLORREF VdWallColorRaw(int i, COLORREF def) { DWORD v = RegGetDword((L"VdWallColor" + std::to_wstring(i)).c_str(), 0xFFFFFFFF); return v != 0xFFFFFFFF ? (COLORREF)(v & 0xFFFFFF) : def; }
static COLORREF VdWallGradARaw(int i, COLORREF def) { DWORD v = RegGetDword((L"VdWallGradA" + std::to_wstring(i)).c_str(), 0xFFFFFFFF); return v != 0xFFFFFFFF ? (COLORREF)(v & 0xFFFFFF) : def; }
static COLORREF VdWallGradBRaw(int i, COLORREF def) { DWORD v = RegGetDword((L"VdWallGradB" + std::to_wstring(i)).c_str(), 0xFFFFFFFF); return v != 0xFFFFFFFF ? (COLORREF)(v & 0xFFFFFF) : def; }
static int VdWallGradDirRaw(int i, int def) {
    int v = (int)RegGetDword((L"VdWallGradDir" + std::to_wstring(i)).c_str(), (DWORD)-1);
    return (v >= 0 && v <= 2) ? v : def;
}
static int VdLiveWallRaw(int i) { return (int)RegGetDword((L"VdLiveWall" + std::to_wstring(i)).c_str(), (DWORD)-1); }
static int VdHideIconsRaw(int i) { return (int)RegGetDword((L"VdHideIcons" + std::to_wstring(i)).c_str(), (DWORD)-1); }
static int VdWidgetsOnRaw(int i) { return (int)RegGetDword((L"VdWidgetsOn" + std::to_wstring(i)).c_str(), (DWORD)-1); }
static int VdDeskPageRaw(int i) { return (int)RegGetDword((L"VdDeskPage" + std::to_wstring(i)).c_str(), (DWORD)-1); }

static bool VdHasCustomWallpaper(int i) {
    int k = VdWallKindRaw(i);
    if (k >= 0 && k <= 4) return true;
    if (!VdWallpaperRaw(i).empty()) return true;
    if (VdLiveWallRaw(i) >= 0) return true;
    return false;
}

static void VdClearCustomWallpaper(int i) {
    std::wstring s = std::to_wstring(i);
    RegSetDword((L"VdWallKind" + s).c_str(), (DWORD)-1);
    RegSetStr((L"VdWallpaper" + s).c_str(), L"");
    RegSetDword((L"VdWallpaperMode" + s).c_str(), (DWORD)-1);
    RegSetDword((L"VdLiveWall" + s).c_str(), (DWORD)-1);
}

static void VdSetHideIcons(int i, bool hide) {
    RegSetDword((L"VdHideIcons" + std::to_wstring(i)).c_str(), hide ? 1u : 0u);
    if (g_vdCount < 2) RegSetDword(L"DeskHideIcons", hide ? 1u : 0u);
    if (i == g_vdCur) {
        g_deskHideIcons = hide;
        if (g_desktop) InvalidateRect(g_desktop, nullptr, FALSE);
    }
}

static void VdSetWidgetsOn(int i, int state) { // -1 = inherit global, 0 = off, 1 = on
    RegSetDword((L"VdWidgetsOn" + std::to_wstring(i)).c_str(), (DWORD)state);
}

static void VdSetLiveWall(int i, int mode) { // -1 = inherit global, 0..4 = per-desktop live wallpaper
    RegSetDword((L"VdLiveWall" + std::to_wstring(i)).c_str(), (DWORD)mode);
}

// ============================================================================
// 1. 60 FPS macOS-Style Horizontal Slide Transition Overlay (CLS_VDSLIDE)
// ============================================================================
struct VdSlideState {
    HWND wnd = nullptr;
    HBITMAP fromBmp = nullptr;
    HBITMAP toBmp = nullptr;
    int w = 0, h = 0, topY = 0;
    int dir = 1;            // +1 = sliding right (next Space), -1 = sliding left (prev Space)
    ULONGLONG t0 = 0;
    DWORD durMs = 240;
    bool active = false;
    BackBuf bb;
};
static VdSlideState g_vdSlide;

static HBITMAP VdCaptureScreenRect(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return nullptr;
    HDC sdc = GetDC(nullptr);
    if (!sdc) return nullptr;
    HDC mdc = CreateCompatibleDC(sdc);
    HBITMAP bmp = CreateCompatibleBitmap(sdc, w, h);
    if (mdc && bmp) {
        HGDIOBJ old = SelectObject(mdc, bmp);
        BitBlt(mdc, 0, 0, w, h, sdc, x, y, SRCCOPY);
        SelectObject(mdc, old);
    }
    if (mdc) DeleteDC(mdc);
    ReleaseDC(nullptr, sdc);
    return bmp;
}

static void VdSlideFreeBmps() {
    if (g_vdSlide.fromBmp) { DeleteObject(g_vdSlide.fromBmp); g_vdSlide.fromBmp = nullptr; }
    if (g_vdSlide.toBmp)   { DeleteObject(g_vdSlide.toBmp);   g_vdSlide.toBmp   = nullptr; }
}

static void VdSlideStop() {
    g_vdSlide.active = false;
    if (g_vdSlide.wnd && IsWindow(g_vdSlide.wnd)) {
        KillTimer(g_vdSlide.wnd, 1);
        ShowWindow(g_vdSlide.wnd, SW_HIDE);
    }
    VdSlideFreeBmps();
}

static double VdEaseOutCubic(double t) {
    if (t <= 0.0) return 0.0;
    if (t >= 1.0) return 1.0;
    double inv = 1.0 - t;
    return 1.0 - inv * inv * inv;
}

static LRESULT CALLBACK VdSlideProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_TIMER:
        if (w == 1) {
            ULONGLONG dt = GetTickCount64() - g_vdSlide.t0;
            if (!g_vdSlide.active || dt >= g_vdSlide.durMs) {
                VdSlideStop();
            } else {
                InvalidateRect(h, nullptr, FALSE);
            }
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        int W = rc.right, H = rc.bottom;
        if (W > 0 && H > 0) {
            HDC mem = g_vdSlide.bb.Ensure(dc, W, H);
            if (mem) {
                const int gutter = Sc(24);
                double rawT = g_vdSlide.active
                    ? (double)(GetTickCount64() - g_vdSlide.t0) / (double)imax(1u, (unsigned)g_vdSlide.durMs)
                    : 0.0;
                double p = VdEaseOutCubic(rawT);
                int shift = (int)(p * (double)(W + gutter) + 0.5);

                // Dark macOS Space gutter background
                HBRUSH br = CreateSolidBrush(RGB(10, 12, 16));
                RECT full = { 0, 0, W, H };
                FillRect(mem, &full, br);
                DeleteObject(br);

                HDC srcDc = CreateCompatibleDC(dc);
                if (srcDc) {
                    if (g_vdSlide.fromBmp) {
                        HGDIOBJ o = SelectObject(srcDc, g_vdSlide.fromBmp);
                        int fx = -g_vdSlide.dir * shift;
                        BitBlt(mem, fx, 0, W, H, srcDc, 0, 0, SRCCOPY);
                        SelectObject(srcDc, o);
                    }
                    if (g_vdSlide.toBmp) {
                        HGDIOBJ o = SelectObject(srcDc, g_vdSlide.toBmp);
                        int tx = g_vdSlide.dir * (W + gutter - shift);
                        BitBlt(mem, tx, 0, W, H, srcDc, 0, 0, SRCCOPY);
                        SelectObject(srcDc, o);
                    }
                    DeleteDC(srcDc);
                }
                BitBlt(dc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
            }
        }
        EndPaint(h, &ps);
        return 0; }
    case WM_DESTROY:
        KillTimer(h, 1);
        g_vdSlide.bb.Release();
        VdSlideFreeBmps();
        g_vdSlide.wnd = nullptr;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static bool VdSlideEnsureWindow() {
    if (g_vdSlide.wnd && IsWindow(g_vdSlide.wnd)) return true;
    if (!g_inst) return false;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = VdSlideProc;
    wc.hInstance = g_inst;
    wc.lpszClassName = CLS_VDSLIDE;
    RegisterClassExW(&wc);
    g_vdSlide.wnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
        CLS_VDSLIDE, L"", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, g_inst, nullptr);
    return g_vdSlide.wnd != nullptr;
}

static void VdAnimBegin(int fromDesk, int toDesk, bool animate) {
    if (!animate || !g_anim || !g_vdSlideAnim || !g_desktop || !IsWindowVisible(g_desktop)) return;
    VdSlideStop();
    if (!VdSlideEnsureWindow()) return;

    int barH = g_autoHide ? 0 : TASKBAR_H;
    int topY = g_barTop ? barH : 0;
    int slideH = imax(64, g_scrH - barH);
    int slideW = imax(64, g_scrW);

    g_vdSlide.w = slideW;
    g_vdSlide.h = slideH;
    g_vdSlide.topY = topY;
    // Pick natural shortest direction (wrapping right from last->0 slides right, wrapping left 0->last slides left)
    int diff = toDesk - fromDesk;
    if (g_vdCount > 2 && fromDesk == g_vdCount - 1 && toDesk == 0) g_vdSlide.dir = +1;
    else if (g_vdCount > 2 && fromDesk == 0 && toDesk == g_vdCount - 1) g_vdSlide.dir = -1;
    else g_vdSlide.dir = (diff >= 0) ? +1 : -1;

    g_vdSlide.fromBmp = VdCaptureScreenRect(0, topY, slideW, slideH);
    if (!g_vdSlide.fromBmp) return;

    // Show frozen outgoing frame immediately so the switch underneath has ZERO flicker/pop
    g_vdSlide.active = false;
    SetWindowPos(g_vdSlide.wnd, HWND_TOPMOST, 0, topY, slideW, slideH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    RedrawWindow(g_vdSlide.wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
}

static void VdAnimPlay(int fromDesk, int toDesk) {
    (void)fromDesk; (void)toDesk;
    if (!g_vdSlide.fromBmp || !g_vdSlide.wnd || !IsWindow(g_vdSlide.wnd)) return;
    // Ensure incoming desktop surface is freshly painted before capturing the target frame
    if (g_desktop) RedrawWindow(g_desktop, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    ShowWindow(g_vdSlide.wnd, SW_HIDE);
    g_vdSlide.toBmp = VdCaptureScreenRect(0, g_vdSlide.topY, g_vdSlide.w, g_vdSlide.h);
    if (!g_vdSlide.toBmp) { VdSlideStop(); return; }

    g_vdSlide.t0 = GetTickCount64();
    g_vdSlide.durMs = 240;
    g_vdSlide.active = true;
    SetWindowPos(g_vdSlide.wnd, HWND_TOPMOST, 0, g_vdSlide.topY, g_vdSlide.w, g_vdSlide.h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    RedrawWindow(g_vdSlide.wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    SetTimer(g_vdSlide.wnd, 1, 16, nullptr); // 60 FPS smooth slide
}

// ============================================================================
// 2. macOS-Style Floating Glass Space Indicator Pill HUD (CLS_VDHUD)
// ============================================================================
static HWND g_vdHudWnd = nullptr;
static ULONGLONG g_vdHudT0 = 0;
static int g_vdHudDesk = 0;
static bool g_vdHudLastUlwOk = false;

static int VdCountWindowsOn(int desk) {
    int n = 0;
    for (const auto& kv : g_vdOf) if ((kv.second == desk || kv.second == -1) && IsWindow(kv.first)) ++n;
    return n;
}

static void VdHudRender(HWND h, BYTE masterAlpha) {
    if (!h || !IsWindow(h)) return;
    RECT cr; GetClientRect(h, &cr);
    int W = cr.right, H = cr.bottom;
    if (W <= 0 || H <= 0) return;

    HDC sdc = GetDC(nullptr);
    HDC mdc = CreateCompatibleDC(sdc);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(mdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib) {
        HGDIOBJ old = SelectObject(mdc, dib);
        {
            Graphics g(mdc);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
            g.Clear(Color(0, 0, 0, 0));

            // Translucent dark-glass pill with specular rim
            GraphicsPath pill;
            RoundRectPath(pill, 1.f, 1.f, (REAL)(W - 2), (REAL)(H - 2), (REAL)(H / 2 - 1));
            SolidBrush bg(Color(224, 16, 20, 28));
            g.FillPath(&bg, &pill);

            // Subtle accent top sheen
            LinearGradientBrush sheen(Point(0, 0), Point(0, H / 2), Color(42, 255, 255, 255), Color(0, 255, 255, 255));
            g.FillPath(&sheen, &pill);

            Pen rim(Color(90, 255, 255, 255), 1.1f);
            g.DrawPath(&rim, &pill);

            // Space name + window count
            std::wstring title = VdName(g_vdHudDesk);
            int wc = VdCountWindowsOn(g_vdHudDesk);
            std::wstring sub = std::to_wstring(g_vdHudDesk + 1) + L" / " + std::to_wstring(g_vdCount)
                             + (wc > 0 ? (L"  \u00B7  " + std::to_wstring(wc) + (wc == 1 ? L" app" : L" apps")) : L"  \u00B7  Clean");
            DrawTextC(g, title, RGB(246, 249, 255), RectF((REAL)Sc(16), (REAL)Sc(7), (REAL)(W - Sc(32)), (REAL)Sc(20)), 10.5f, true, StringAlignmentCenter);
            DrawTextC(g, sub,   RGB(162, 174, 192), RectF((REAL)Sc(16), (REAL)Sc(25), (REAL)(W - Sc(32)), (REAL)Sc(15)), 7.8f, false, StringAlignmentCenter);

            // Row of macOS Space indicator pills (active pill elongated in C_ACCENT)
            int n = imax(1, imin(VD_MAX, g_vdCount));
            int dotW = Sc(8), actW = Sc(22), dotH = Sc(6), gap = Sc(6);
            int totalW = (n - 1) * (dotW + gap) + actW;
            int sx = (W - totalW) / 2;
            int sy = H - Sc(14);
            for (int i = 0; i < n; ++i) {
                bool cur = (i == g_vdHudDesk);
                int pw = cur ? actW : dotW;
                GraphicsPath dp;
                RoundRectPath(dp, (REAL)sx, (REAL)sy, (REAL)pw, (REAL)dotH, (REAL)(dotH / 2));
                Color col = cur
                    ? Color(255, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT))
                    : (VdHasWindows(i) ? Color(185, 225, 232, 245) : Color(78, 255, 255, 255));
                SolidBrush db(col);
                g.FillPath(&db, &dp);
                sx += pw + gap;
            }
            g.Flush(FlushIntentionSync);
        }
        RECT wr; GetWindowRect(h, &wr);
        POINT pos = { wr.left, wr.top }, src = { 0, 0 };
        SIZE sz = { W, H };
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, masterAlpha, AC_SRC_ALPHA };
        g_vdHudLastUlwOk = UpdateLayeredWindow(h, sdc, &pos, &sz, mdc, &src, 0, &bf, ULW_ALPHA) != FALSE;
        SelectObject(mdc, old);
        DeleteObject(dib);
    }
    DeleteDC(mdc);
    ReleaseDC(nullptr, sdc);
}

static int g_vdHudLastAlpha = -1;
static int g_vdHudLastDesk = -1;
static LRESULT CALLBACK VdHudProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_TIMER:
        if (w == 1) {
            ULONGLONG dt = GetTickCount64() - g_vdHudT0;
            const ULONGLONG fadeIn = 90, hold = 900, fadeOut = 240;
            if (dt >= fadeIn + hold + fadeOut) {
                KillTimer(h, 1);
                g_vdHudLastAlpha = -1;
                ShowWindow(h, SW_HIDE);
            } else {
                BYTE a = 255;
                if (dt < fadeIn) a = (BYTE)(255 * dt / fadeIn);
                else if (dt > fadeIn + hold) a = (BYTE)(255 * (fadeIn + hold + fadeOut - dt) / fadeOut);
                if ((int)a != g_vdHudLastAlpha || g_vdHudDesk != g_vdHudLastDesk) {
                    g_vdHudLastAlpha = (int)a;
                    g_vdHudLastDesk = g_vdHudDesk;
                    VdHudRender(h, a);
                }
            }
        }
        return 0;
    case WM_DESTROY:
        KillTimer(h, 1);
        g_vdHudLastAlpha = -1;
        g_vdHudWnd = nullptr;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void VdHudShow(int desk) {
    if (!g_vdHudOn || !g_inst || g_vdCount < 2) return;
    if (!g_desktop || !IsWindowVisible(g_desktop)) return; // silent during headless --self-test
    g_vdHudDesk = desk;
    g_vdHudT0 = GetTickCount64();
    int W = imax(Sc(210), Sc(120) + g_vdCount * Sc(16));
    int H = Sc(60);
    int x = (g_scrW - W) / 2;
    int y = g_barTop ? (TASKBAR_H + Sc(18)) : Sc(24);
    if (!g_vdHudWnd || !IsWindow(g_vdHudWnd)) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = VdHudProc;
        wc.hInstance = g_inst;
        wc.lpszClassName = CLS_VDHUD;
        RegisterClassExW(&wc);
        g_vdHudWnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
            CLS_VDHUD, L"", WS_POPUP, x, y, W, H, nullptr, nullptr, g_inst, nullptr);
    }
    if (!g_vdHudWnd) return;
    RECT cur = {}; GetWindowRect(g_vdHudWnd, &cur);
    RECT want = { x, y, x + W, y + H };
    if (!FlickerRectEq(cur, want))
        SetWindowPos(g_vdHudWnd, HWND_TOPMOST, x, y, W, H, SWP_NOACTIVATE | SWP_NOREDRAW);
    BYTE initAlpha = IsWindowVisible(g_vdHudWnd) ? 255 : 24;
    g_vdHudLastAlpha = (int)initAlpha;
    g_vdHudLastDesk = desk;
    VdHudRender(g_vdHudWnd, initAlpha);
    if (!IsWindowVisible(g_vdHudWnd)) ShowWindow(g_vdHudWnd, SW_SHOWNOACTIVATE);
    SetTimer(g_vdHudWnd, 1, 16, nullptr);
}

static void VdWheelSwitch(int delta) {
    if (g_vdCount < 2 || delta == 0) return;
    ULONGLONG now = GetTickCount64();
    if (now - g_vdGestureTick < 260ULL) return;
    g_vdGestureTick = now;
    int to = ((g_vdCur + (delta > 0 ? 1 : -1)) % g_vdCount + g_vdCount) % g_vdCount;
    VdSwitch(to);
}
