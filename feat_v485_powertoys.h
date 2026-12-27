#pragma once
// ----------------------------------------------------------------------------
// feat_v485_powertoys.h  —  StarDesktop 4.85.0 PowerToys Suite + Grab & Move
//
// Zero-dependency native Win32/GDI+ utilities modeled after Microsoft PowerToys
// plus Linux/KDE-style Alt+Drag window management:
//   1. Grab & Move + Grab & Resize  (Left Alt+Left-Drag / Right-Drag anywhere;
//      auto-unmaximizes smoothly, snaps into FancyZones when Shift is held)
//   2. Find My Mouse                (Double-tap Left Ctrl alone -> spotlight)
//   3. Mouse Click Highlighter      (Fading translucent gold/cyan click rings)
//   4. Mouse Pointer Crosshairs     (Win+Alt+P -> full-screen click-through)
//   5. Mouse Jump                   (Win+Shift+J -> multi-monitor warp map)
//   6. Screen Ruler                 (Win+Alt+M -> Bounds / Spacing / H / V)
//   7. Always On Top Border Ring    (Colored glowing border on Win+Ctrl+T)
//   8. Crop and Lock                (Win+Ctrl+Shift+T -> live cropped mini-win)
//   9. Advanced Paste Palette       (Win+Ctrl+Alt+V plain / Win+Shift+Alt+V UI)
//  10. Quick Accent Picker          (Win+Alt+A -> zero-interference char bar)
//  11. Image Resizer                (:imgresize <path> [preset|WxH|N%])
//  12. PowerToys Hub                (:powertoys / :pt launcher menu + Settings)
//
// All passive overlays use WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE
// + UpdateLayeredWindow(ULW_ALPHA) so they NEVER steal keyboard focus or block
// typing/clicking. Windows XP SP3 safe (uses xp-compat.h DWM shims + fallbacks).
// ----------------------------------------------------------------------------

// Dedicated WM_APP messages for PowerToys (WM_APP + 84 .. WM_APP + 92)
static const UINT WM_APP_PT_GRAB       = WM_APP + 84; // wParam: 1=start, 2=move, 3=end
static const UINT WM_APP_PT_FINDMOUSE  = WM_APP + 85; // double Left-Ctrl spotlight trigger
static const UINT WM_APP_PT_CLICKRING  = WM_APP + 86; // wParam: 0=L,1=R,2=M; lParam: MAKELONG(x,y)
static const UINT WM_APP_PT_CROSSHAIR  = WM_APP + 87; // toggle crosshairs
static const UINT WM_APP_PT_RULER      = WM_APP + 88; // open screen ruler
static const UINT WM_APP_PT_MOUSEJUMP  = WM_APP + 89; // open mouse jump
static const UINT WM_APP_PT_CROPLOCK   = WM_APP + 90; // open crop and lock
static const UINT WM_APP_PT_ADVPASTE   = WM_APP + 91; // wParam: 1=plain now, 0=palette
static const UINT WM_APP_PT_ACCENT     = WM_APP + 92; // open quick accent picker

// Persistent PowerToys toggles (declared near top of main.cpp so Settings & feat_v479_settings.h see them)
static void PtLoadSettings() {
    g_ptGrabMoveOn    = RegGetDword(L"GrabMoveOn", 1) != 0;
    g_ptGrabMod       = (int)RegGetDword(L"GrabMoveMod", 0);
    if (g_ptGrabMod < 0 || g_ptGrabMod > 2) g_ptGrabMod = 0;
    g_ptGrabResizeOn  = RegGetDword(L"GrabResizeOn", 1) != 0;
    g_ptFindMyMouseOn = RegGetDword(L"PtFindMyMouse", 1) != 0;
    g_ptHighlightOn   = RegGetDword(L"PtMouseHighlight", 0) != 0;
    g_ptCrosshairOn   = RegGetDword(L"PtCrosshair", 0) != 0;
    g_ptAotBorderOn   = RegGetDword(L"PtAotBorder", 1) != 0;
}

// Forward declarations for helpers defined later in main.cpp
static void PtCrosshairApply(bool on);
static void PtAotRefreshAll();
static void PtAotDestroyAll();
static void PtFindMouseStop();
static void PtHighlightDestroy();
static void PtCropDestroyAll();

// Common helper: create a 32bpp top-down DIB and present via UpdateLayeredWindow
static bool PtPresentLayered(HWND h, int vx, int vy, int w, int hgt,
                             const std::function<void(Gdiplus::Graphics&, int, int)>& paintFn) {
    if (!h || w <= 0 || hgt <= 0) return false;
    HDC sdc = GetDC(nullptr);
    if (!sdc) return false;
    HDC mdc = CreateCompatibleDC(sdc);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -hgt;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (bmp && bits) {
        memset(bits, 0, (size_t)w * (size_t)hgt * 4);
        HGDIOBJ old = SelectObject(mdc, bmp);
        {
            Gdiplus::Graphics g(mdc);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
            paintFn(g, w, hgt);
            g.Flush(Gdiplus::FlushIntentionSync);
        }
        POINT ptDst = { vx, vy };
        SIZE  sz    = { w, hgt };
        POINT ptSrc = { 0, 0 };
        BLENDFUNCTION bf = {};
        bf.BlendOp = AC_SRC_OVER;
        bf.SourceConstantAlpha = 255;
        bf.AlphaFormat = AC_SRC_ALPHA;
        ok = UpdateLayeredWindow(h, sdc, &ptDst, &sz, mdc, &ptSrc, 0, &bf, ULW_ALPHA) != FALSE;
        SelectObject(mdc, old);
        DeleteObject(bmp);
    }
    DeleteDC(mdc);
    ReleaseDC(nullptr, sdc);
    return ok;
}

static RECT PtVirtualScreenRect() {
    RECT r;
    r.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    r.top  = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w  = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int h  = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (w <= 0) { r.left = 0; w = g_scrW > 0 ? g_scrW : 1920; }
    if (h <= 0) { r.top = 0;  h = g_scrH > 0 ? g_scrH : 1080; }
    r.right = r.left + w;
    r.bottom = r.top + h;
    return r;
}

static void PtSendUnicodeChar(wchar_t ch) {
    INPUT in[2] = {};
    in[0].type = INPUT_KEYBOARD;
    in[0].ki.wScan = ch;
    in[0].ki.dwFlags = KEYEVENTF_UNICODE;
    in[1].type = INPUT_KEYBOARD;
    in[1].ki.wScan = ch;
    in[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
    SendInput(2, in, sizeof(INPUT));
}

// ============================================================================
// 1. GRAB & MOVE + GRAB & RESIZE (Left Alt+Drag / Win+Drag anywhere on window)
// ============================================================================
enum {
    PT_EDGE_L = 1,
    PT_EDGE_R = 2,
    PT_EDGE_T = 4,
    PT_EDGE_B = 8
};

// Pure geometry helper: pick resize edges from cursor's 3x3 quadrant inside wr
static int PtGrabResizeEdges(const RECT& wr, POINT pt) {
    int w = wr.right - wr.left;
    int h = wr.bottom - wr.top;
    if (w <= 0 || h <= 0) return PT_EDGE_R | PT_EDGE_B;
    int rx = pt.x - wr.left;
    int ry = pt.y - wr.top;
    int edges = 0;
    if (rx < w / 3) edges |= PT_EDGE_L;
    else if (rx >= (w * 2) / 3) edges |= PT_EDGE_R;
    if (ry < h / 3) edges |= PT_EDGE_T;
    else if (ry >= (h * 2) / 3) edges |= PT_EDGE_B;
    if (edges == 0) edges = PT_EDGE_R | PT_EDGE_B; // center defaults to bottom-right
    return edges;
}

// Pure geometry helper: compute moved rectangle (handles unmaximize smoothly)
static RECT PtGrabComputeMove(const RECT& startRect, POINT startPt, POINT curPt,
                              bool wasZoomed, const RECT& restoredRect, bool& didUnmax) {
    int dx = curPt.x - startPt.x;
    int dy = curPt.y - startPt.y;
    didUnmax = false;
    if (wasZoomed) {
        int sw = startRect.right - startRect.left;
        int rw = restoredRect.right - restoredRect.left;
        int rh = restoredRect.bottom - restoredRect.top;
        if (rw < 200) rw = imax(200, sw * 2 / 3);
        if (rh < 140) rh = imax(140, (startRect.bottom - startRect.top) * 2 / 3);
        double fracX = sw > 0 ? (double)(startPt.x - startRect.left) / (double)sw : 0.5;
        if (fracX < 0.1) fracX = 0.1; if (fracX > 0.9) fracX = 0.9;
        int nl = curPt.x - (int)(fracX * rw);
        int nt = curPt.y - imin(rh / 3, Sc(28));
        didUnmax = true;
        RECT r = { nl, nt, nl + rw, nt + rh };
        return r;
    }
    RECT r = { startRect.left + dx, startRect.top + dy, startRect.right + dx, startRect.bottom + dy };
    return r;
}

// Pure geometry helper: compute resized rectangle with minimum-size clamping
static RECT PtGrabComputeResize(const RECT& startRect, POINT startPt, POINT curPt,
                                int edges, int minW, int minH) {
    int dx = curPt.x - startPt.x;
    int dy = curPt.y - startPt.y;
    RECT r = startRect;
    if (edges & PT_EDGE_L) {
        r.left = startRect.left + dx;
        if (r.right - r.left < minW) r.left = r.right - minW;
    } else if (edges & PT_EDGE_R) {
        r.right = startRect.right + dx;
        if (r.right - r.left < minW) r.right = r.left + minW;
    }
    if (edges & PT_EDGE_T) {
        r.top = startRect.top + dy;
        if (r.bottom - r.top < minH) r.top = r.bottom - minH;
    } else if (edges & PT_EDGE_B) {
        r.bottom = startRect.bottom + dy;
        if (r.bottom - r.top < minH) r.bottom = r.top + minH;
    }
    return r;
}

struct PtGrabState {
    int   mode = 0;         // 0=idle, 1=move, 2=resize
    HWND  hwnd = nullptr;
    POINT startPt = {};
    POINT curPt = {};
    RECT  startRect = {};
    RECT  restoredRect = {};
    bool  wasZoomed = false;
    bool  unmaxDone = false;
    bool  shiftAtDrop = false;
    int   edges = 0;
    ULONGLONG startTick = 0;
};
static PtGrabState g_ptGrab;
static volatile LONG g_ptGrabPending = 0;

static bool PtGrabWindowEligible(HWND root, bool forResize) {
    if (!root || !IsWindow(root) || !IsWindowVisible(root) || IsIconic(root)) return false;
    if (WinFxOurs(root)) return false;
    wchar_t cls[64] = {};
    GetClassNameW(root, cls, 64);
    if (_wcsicmp(cls, L"Progman") == 0 || _wcsicmp(cls, L"WorkerW") == 0 ||
        _wcsicmp(cls, L"Shell_TrayWnd") == 0 || _wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0 ||
        _wcsicmp(cls, L"#32768") == 0 || _wcsicmp(cls, L"tooltips_class32") == 0)
        return false;
    LONG_PTR st = GetWindowLongPtrW(root, GWL_STYLE);
    LONG_PTR ex = GetWindowLongPtrW(root, GWL_EXSTYLE);
    if (ex & WS_EX_NOACTIVATE) return false;
    if (forResize) {
        if (!(st & WS_THICKFRAME)) return false;
        if (IsZoomed(root)) return false;
    } else {
        // Must look like a real movable window (caption, thickframe, dialog, or bordered app)
        if (!(st & (WS_CAPTION | WS_THICKFRAME | WS_DLGFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)))
            return false;
    }
    return true;
}

static bool PtGrabModifierHeld(bool& usedWin, bool& usedAlt) {
    usedWin = false; usedAlt = false;
    bool lAlt = (GetAsyncKeyState(VK_LMENU) & 0x8000) != 0;
    bool rAlt = (GetAsyncKeyState(VK_RMENU) & 0x8000) != 0;
    bool leftAltOnly = lAlt && !rAlt; // never treat AltGr as Grab & Move modifier
    bool win = ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) != 0;
    if (g_ptGrabMod == 0) { usedAlt = leftAltOnly; return leftAltOnly; }
    if (g_ptGrabMod == 1) { usedWin = win; return win; }
    if (leftAltOnly) { usedAlt = true; return true; }
    if (win) { usedWin = true; return true; }
    return false;
}

// Called from LLMouseProcImpl: tiny, non-blocking, returns true to swallow mouse event
static bool PtGrabHookMouse(WPARAM wp, const MSLLHOOKSTRUCT* m) {
    if (!g_ptGrabMoveOn || !m || (m->flags & LLMHF_INJECTED) || g_ptOverlayActive) return false;
    if (wp == WM_LBUTTONDOWN || (wp == WM_RBUTTONDOWN && g_ptGrabResizeOn)) {
        if (g_ptGrab.mode != 0) return false;
        bool usedWin = false, usedAlt = false;
        if (!PtGrabModifierHeld(usedWin, usedAlt)) return false;
        // Avoid interfering with Ctrl+Alt or Alt+Shift app-specific gestures (e.g., Photoshop/Blender)
        if (usedAlt && ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0)) return false;
        HWND hit = WindowFromPoint(m->pt);
        HWND root = hit ? GetAncestor(hit, GA_ROOT) : nullptr;
        bool isResize = (wp == WM_RBUTTONDOWN);
        if (!PtGrabWindowEligible(root, isResize)) return false;
        RECT wr = {};
        if (!GetWindowRect(root, &wr)) return false;

        g_ptGrab.mode = isResize ? 2 : 1;
        g_ptGrab.hwnd = root;
        g_ptGrab.startPt = m->pt;
        g_ptGrab.curPt = m->pt;
        g_ptGrab.startRect = wr;
        g_ptGrab.wasZoomed = (!isResize && IsZoomed(root) != FALSE);
        g_ptGrab.unmaxDone = false;
        g_ptGrab.shiftAtDrop = false;
        g_ptGrab.restoredRect = wr;
        if (g_ptGrab.wasZoomed) {
            WINDOWPLACEMENT wpl = {}; wpl.length = sizeof(wpl);
            if (GetWindowPlacement(root, &wpl)) g_ptGrab.restoredRect = wpl.rcNormalPosition;
        }
        g_ptGrab.edges = isResize ? PtGrabResizeEdges(wr, m->pt) : 0;
        g_ptGrab.startTick = GetTickCount64();

        if (usedAlt) InjectMask(); // prevent Left Alt release from activating app menu bar
        if (usedWin) { g_winTap.MarkUsed(); g_winUsed = true; }
        InterlockedExchange(&g_ptGrabPending, 0);
        if (g_taskbar) PostMessageW(g_taskbar, WM_APP_PT_GRAB, 1, 0);
        return true;
    }
    if (wp == WM_MOUSEMOVE && g_ptGrab.mode != 0) {
        g_ptGrab.curPt = m->pt;
        if (InterlockedExchange(&g_ptGrabPending, 1) == 0 && g_taskbar)
            PostMessageW(g_taskbar, WM_APP_PT_GRAB, 2, 0);
        return false; // never block cursor movement
    }
    if ((wp == WM_LBUTTONUP && g_ptGrab.mode == 1) || (wp == WM_RBUTTONUP && g_ptGrab.mode == 2)) {
        g_ptGrab.curPt = m->pt;
        g_ptGrab.shiftAtDrop = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        g_ptGrab.mode = 0;
        InterlockedExchange(&g_ptGrabPending, 0);
        if (g_taskbar) PostMessageW(g_taskbar, WM_APP_PT_GRAB, 3, 0);
        return true; // swallow matching release so no stray click or context menu opens
    }
    return false;
}

static void PtGrabCancel() {
    g_ptGrab.mode = 0;
    g_ptGrab.hwnd = nullptr;
    InterlockedExchange(&g_ptGrabPending, 0);
}

// Executed on UI thread via WM_APP_PT_GRAB (never blocks WH_MOUSE_LL!)
static void PtGrabApplyAsync(WPARAM phase) {
    if (phase == 1) {
        HWND w = g_ptGrab.hwnd;
        if (w && IsWindow(w) && GetForegroundWindow() != w)
            SetWindowPos(w, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        return;
    }
    if (phase == 2) {
        InterlockedExchange(&g_ptGrabPending, 0);
        if (g_ptGrab.mode == 0 || !g_ptGrab.hwnd || !IsWindow(g_ptGrab.hwnd)) { PtGrabCancel(); return; }
        // Safety net: if mouse button was released without hook seeing it, end cleanly
        bool btnDown = (g_ptGrab.mode == 1)
            ? ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0)
            : ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0);
        if (!btnDown && (GetTickCount64() - g_ptGrab.startTick > 120)) { PtGrabCancel(); return; }

        HWND w = g_ptGrab.hwnd;
        if (g_ptGrab.mode == 1) {
            if (g_ptGrab.wasZoomed && !g_ptGrab.unmaxDone) {
                int dist = abs(g_ptGrab.curPt.x - g_ptGrab.startPt.x) + abs(g_ptGrab.curPt.y - g_ptGrab.startPt.y);
                if (dist < Sc(8)) return;
                bool didUnmax = false;
                RECT nr = PtGrabComputeMove(g_ptGrab.startRect, g_ptGrab.startPt, g_ptGrab.curPt,
                                            true, g_ptGrab.restoredRect, didUnmax);
                ShowWindowAsync(w, SW_SHOWNORMAL);
                g_ptGrab.unmaxDone = true;
                g_ptGrab.wasZoomed = false;
                g_ptGrab.startRect = nr;
                g_ptGrab.startPt = g_ptGrab.curPt;
                SetWindowPos(w, nullptr, nr.left, nr.top, nr.right - nr.left, nr.bottom - nr.top,
                             SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
                return;
            }
            bool dummy = false;
            RECT nr = PtGrabComputeMove(g_ptGrab.startRect, g_ptGrab.startPt, g_ptGrab.curPt,
                                        false, g_ptGrab.restoredRect, dummy);
            SetWindowPos(w, nullptr, nr.left, nr.top, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        } else if (g_ptGrab.mode == 2) {
            RECT nr = PtGrabComputeResize(g_ptGrab.startRect, g_ptGrab.startPt, g_ptGrab.curPt,
                                          g_ptGrab.edges, Sc(180), Sc(100));
            SetWindowPos(w, nullptr, nr.left, nr.top, nr.right - nr.left, nr.bottom - nr.top,
                         SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        }
        return;
    }
    if (phase == 3) {
        HWND w = g_ptGrab.hwnd;
        POINT pt = g_ptGrab.curPt;
        bool shiftDrop = g_ptGrab.shiftAtDrop;
        int moved = abs(pt.x - g_ptGrab.startPt.x) + abs(pt.y - g_ptGrab.startPt.y);
        g_ptGrab.hwnd = nullptr;
        // Seamless FancyZones integration: Alt+Shift+Drag drop into custom zone snaps it!
        if (shiftDrop && moved > Sc(6) && w && IsWindow(w) && g_taskbar)
            PostMessageW(g_taskbar, WM_APP_ZONEDROP, (WPARAM)w, MAKELONG(pt.x, pt.y));
        PtAotRefreshAll();
    }
}

// ============================================================================
// 2. MOUSE UTILITIES: FIND MY MOUSE, CLICK HIGHLIGHTER, CROSSHAIRS, MOUSE JUMP
// ============================================================================

// 2a. Pure state machine for lone double-tap Left Ctrl (never fires on Ctrl+key or AltGr!)
struct PtDoubleCtrlTap {
    bool lCtrlDown = false;
    bool spoiled = false;
    ULONGLONG lastReleaseTick = 0;

    bool OnKey(UINT vk, bool down, bool up, bool altGr, ULONGLONG now, ULONGLONG windowMs = 380) {
        if (altGr) { lCtrlDown = false; spoiled = true; lastReleaseTick = 0; return false; }
        if (vk == VK_LCONTROL) {
            if (down) {
                if (!lCtrlDown) { lCtrlDown = true; spoiled = false; }
            } else if (up) {
                bool clean = lCtrlDown && !spoiled;
                lCtrlDown = false;
                spoiled = false;
                if (clean) {
                    if (lastReleaseTick != 0 && (now - lastReleaseTick) <= windowMs) {
                        lastReleaseTick = 0;
                        return true; // double-tap Left Ctrl alone!
                    }
                    lastReleaseTick = now;
                } else {
                    lastReleaseTick = 0;
                }
            }
            return false;
        }
        // Any other key pressed while Ctrl is held or between taps spoils the gesture
        if (down) {
            if (lCtrlDown) spoiled = true;
            lastReleaseTick = 0;
        }
        return false;
    }
    void Reset() { lCtrlDown = false; spoiled = false; lastReleaseTick = 0; }
};
static PtDoubleCtrlTap g_ptCtrlTap;

static const wchar_t* CLS_PT_FINDMOUSE = L"StarDesktopPtFindMouse";
static HWND g_ptFmWnd = nullptr;
static bool g_ptFmActive = false;
static bool g_ptFmFadingOut = false;
static ULONGLONG g_ptFmT0 = 0, g_ptFmLastMove = 0;
static POINT g_ptFmPt = {};

static void PtFindMousePaint() {
    if (!g_ptFmWnd || !g_ptFmActive) return;
    RECT vr = PtVirtualScreenRect();
    ULONGLONG now = GetTickCount64();
    float alphaFrac = 1.f;
    if (!g_ptFmFadingOut) {
        ULONGLONG dt = now - g_ptFmT0;
        alphaFrac = dt < 140 ? (float)dt / 140.f : 1.f;
    } else {
        ULONGLONG dt = now - g_ptFmT0;
        alphaFrac = dt < 160 ? 1.f - (float)dt / 160.f : 0.f;
        if (alphaFrac <= 0.01f) { PtFindMouseStop(); return; }
    }
    int cx = g_ptFmPt.x - vr.left;
    int cy = g_ptFmPt.y - vr.top;
    int rad = Sc(96);
    BYTE scrimA = (BYTE)(175.f * alphaFrac);
    BYTE ringA  = (BYTE)(235.f * alphaFrac);

    PtPresentLayered(g_ptFmWnd, vr.left, vr.top, vr.right - vr.left, vr.bottom - vr.top,
        [&](Gdiplus::Graphics& g, int W, int H) {
            // Paint dark scrim with circular spotlight cutout via EvenOdd GraphicsPath
            Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);
            path.AddRectangle(Gdiplus::Rect(0, 0, W, H));
            path.AddEllipse(cx - rad, cy - rad, rad * 2, rad * 2);
            Gdiplus::SolidBrush sb(Gdiplus::Color(scrimA, 8, 10, 16));
            g.FillPath(&sb, &path);

            // Soft luminous halo rings around the spotlight
            Gdiplus::Pen outer(Gdiplus::Color((BYTE)(ringA / 3), GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)), (Gdiplus::REAL)Sc(8));
            g.DrawEllipse(&outer, cx - rad, cy - rad, rad * 2, rad * 2);
            Gdiplus::Pen rim(Gdiplus::Color(ringA, 255, 255, 255), (Gdiplus::REAL)Sc(2));
            g.DrawEllipse(&rim, cx - rad, cy - rad, rad * 2, rad * 2);
        });
}

static LRESULT CALLBACK PtFindMouseProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_TIMER && w == 1) {
        if (!g_ptFmActive) { KillTimer(h, 1); return 0; }
        POINT p = {}; GetCursorPos(&p);
        ULONGLONG now = GetTickCount64();
        if (p.x != g_ptFmPt.x || p.y != g_ptFmPt.y) {
            g_ptFmPt = p;
            g_ptFmLastMove = now;
        }
        // Dismiss on mouse click or 4.5 s idle
        if (!g_ptFmFadingOut &&
            (((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000) ||
             (now - g_ptFmLastMove > 4500))) {
            g_ptFmFadingOut = true;
            g_ptFmT0 = now;
        }
        PtFindMousePaint();
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void PtFindMouseStop() {
    g_ptFmActive = false;
    g_ptFmFadingOut = false;
    if (g_ptFmWnd) {
        KillTimer(g_ptFmWnd, 1);
        ShowWindow(g_ptFmWnd, SW_HIDE);
    }
}

static void PtFindMouseTrigger() {
    if (!g_ptFmWnd) {
        WNDCLASSEXW wc = {}; wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = PtFindMouseProc; wc.hInstance = g_inst;
        wc.lpszClassName = CLS_PT_FINDMOUSE;
        RegisterClassExW(&wc);
        g_ptFmWnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            CLS_PT_FINDMOUSE, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, g_inst, nullptr);
    }
    if (!g_ptFmWnd) return;
    GetCursorPos(&g_ptFmPt);
    g_ptFmActive = true;
    g_ptFmFadingOut = false;
    g_ptFmT0 = g_ptFmLastMove = GetTickCount64();
    PtFindMousePaint();
    ShowWindow(g_ptFmWnd, SW_SHOWNOACTIVATE);
    SetTimer(g_ptFmWnd, 1, 16, nullptr);
}

// 2b. Mouse Click Highlighter (fading translucent rings around every click)
static const wchar_t* CLS_PT_HIGHLIGHT = L"StarDesktopPtHighlight";
static HWND g_ptHlWnd = nullptr;
static POINT g_ptHlPt = {};
static int g_ptHlBtn = 0; // 0=left(gold), 1=right(cyan), 2=middle(violet)
static ULONGLONG g_ptHlT0 = 0;
static bool g_ptHlShowing = false;

static void PtHighlightPaint() {
    if (!g_ptHlWnd || !g_ptHlShowing) return;
    ULONGLONG dt = GetTickCount64() - g_ptHlT0;
    const ULONGLONG dur = 340;
    if (dt >= dur) {
        g_ptHlShowing = false;
        KillTimer(g_ptHlWnd, 1);
        ShowWindow(g_ptHlWnd, SW_HIDE);
        return;
    }
    float t = (float)dt / (float)dur;
    int sz = Sc(92);
    int vx = g_ptHlPt.x - sz / 2;
    int vy = g_ptHlPt.y - sz / 2;
    BYTE cr = 255, cg = 213, cb = 79; // gold for left click
    if (g_ptHlBtn == 1) { cr = 64; cg = 196; cb = 255; }       // cyan for right click
    else if (g_ptHlBtn == 2) { cr = 186; cg = 136; cb = 255; } // violet for middle click
    BYTE fillA = (BYTE)((1.f - t) * 115.f);
    BYTE rimA  = (BYTE)((1.f - t) * 235.f);
    float rFill = (float)Sc(14) + t * (float)Sc(18);
    float rRim  = (float)Sc(16) + t * (float)Sc(24);

    PtPresentLayered(g_ptHlWnd, vx, vy, sz, sz, [&](Gdiplus::Graphics& g, int W, int H) {
        float cx = W * 0.5f, cy = H * 0.5f;
        Gdiplus::SolidBrush fb(Gdiplus::Color(fillA, cr, cg, cb));
        g.FillEllipse(&fb, cx - rFill, cy - rFill, rFill * 2.f, rFill * 2.f);
        Gdiplus::Pen rp(Gdiplus::Color(rimA, cr, cg, cb), (Gdiplus::REAL)Sc(3));
        g.DrawEllipse(&rp, cx - rRim, cy - rRim, rRim * 2.f, rRim * 2.f);
    });
}

static LRESULT CALLBACK PtHighlightProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_TIMER && w == 1) { PtHighlightPaint(); return 0; }
    return DefWindowProcW(h, m, w, l);
}

static void PtHighlightTrigger(int btn, POINT pt) {
    if (!g_ptHighlightOn) return;
    if (!g_ptHlWnd) {
        WNDCLASSEXW wc = {}; wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = PtHighlightProc; wc.hInstance = g_inst;
        wc.lpszClassName = CLS_PT_HIGHLIGHT;
        RegisterClassExW(&wc);
        g_ptHlWnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            CLS_PT_HIGHLIGHT, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, g_inst, nullptr);
    }
    if (!g_ptHlWnd) return;
    g_ptHlBtn = btn;
    g_ptHlPt = pt;
    g_ptHlT0 = GetTickCount64();
    g_ptHlShowing = true;
    PtHighlightPaint();
    ShowWindow(g_ptHlWnd, SW_SHOWNOACTIVATE);
    SetTimer(g_ptHlWnd, 1, 16, nullptr);
}

static void PtHighlightDestroy() {
    g_ptHlShowing = false;
    if (g_ptHlWnd) { KillTimer(g_ptHlWnd, 1); DestroyWindow(g_ptHlWnd); g_ptHlWnd = nullptr; }
}

// 2c. Mouse Pointer Crosshairs (Win+Alt+P — full-screen click-through crosshairs)
static const wchar_t* CLS_PT_CROSSHAIR = L"StarDesktopPtCrosshair";
static HWND g_ptChWnd = nullptr;
static POINT g_ptChLast = { -99999, -99999 };

static void PtCrosshairPaint(POINT pt) {
    if (!g_ptChWnd || !g_ptCrosshairOn) return;
    RECT vr = PtVirtualScreenRect();
    int cx = pt.x - vr.left;
    int cy = pt.y - vr.top;
    int gap = Sc(22);
    PtPresentLayered(g_ptChWnd, vr.left, vr.top, vr.right - vr.left, vr.bottom - vr.top,
        [&](Gdiplus::Graphics& g, int W, int H) {
            g.SetSmoothingMode(Gdiplus::SmoothingModeNone);
            // Subtle dark outline + crisp accent crosshair lines
            Gdiplus::Pen bgP(Gdiplus::Color(150, 0, 0, 0), (Gdiplus::REAL)Sc(3));
            Gdiplus::Pen fgP(Gdiplus::Color(225, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)), (Gdiplus::REAL)imax(1, Sc(1)));
            auto drawAxis = [&](Gdiplus::Pen& p) {
                if (cx - gap > 0) g.DrawLine(&p, 0, cy, cx - gap, cy);
                if (cx + gap < W) g.DrawLine(&p, cx + gap, cy, W, cy);
                if (cy - gap > 0) g.DrawLine(&p, cx, 0, cx, cy - gap);
                if (cy + gap < H) g.DrawLine(&p, cx, cy + gap, cx, H);
            };
            drawAxis(bgP);
            drawAxis(fgP);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            Gdiplus::Pen ringP(Gdiplus::Color(195, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)), (Gdiplus::REAL)imax(1, Sc(1)));
            g.DrawEllipse(&ringP, cx - gap, cy - gap, gap * 2, gap * 2);
        });
}

static LRESULT CALLBACK PtCrosshairProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_TIMER && w == 1) {
        if (!g_ptCrosshairOn) { KillTimer(h, 1); ShowWindow(h, SW_HIDE); return 0; }
        POINT p = {}; GetCursorPos(&p);
        if (p.x != g_ptChLast.x || p.y != g_ptChLast.y) {
            g_ptChLast = p;
            PtCrosshairPaint(p);
        }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void PtCrosshairApply(bool on) {
    g_ptCrosshairOn = on;
    RegSetDword(L"PtCrosshair", on ? 1 : 0);
    if (!on) {
        if (g_ptChWnd) { KillTimer(g_ptChWnd, 1); ShowWindow(g_ptChWnd, SW_HIDE); }
        g_ptChLast = { -99999, -99999 };
        return;
    }
    if (!g_ptChWnd) {
        WNDCLASSEXW wc = {}; wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = PtCrosshairProc; wc.hInstance = g_inst;
        wc.lpszClassName = CLS_PT_CROSSHAIR;
        RegisterClassExW(&wc);
        g_ptChWnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            CLS_PT_CROSSHAIR, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, g_inst, nullptr);
    }
    if (g_ptChWnd) {
        POINT p = {}; GetCursorPos(&p);
        g_ptChLast = p;
        PtCrosshairPaint(p);
        ShowWindow(g_ptChWnd, SW_SHOWNOACTIVATE);
        SetTimer(g_ptChWnd, 1, 16, nullptr);
    }
}

// 2d. Mouse Jump (Win+Shift+J — live multi-monitor thumbnail warp overlay)
static const wchar_t* CLS_PT_MOUSEJUMP = L"StarDesktopPtMouseJump";
static HWND g_ptMjWnd = nullptr;
static HBITMAP g_ptMjSnap = nullptr;
static RECT g_ptMjVirt = {};
static std::vector<RECT> g_ptMjMons;
static POINT g_ptMjHover = { -1, -1 };

static BOOL CALLBACK PtMjEnumMon(HMONITOR, HDC, LPRECT pr, LPARAM lp) {
    auto* v = (std::vector<RECT>*)lp;
    if (pr) v->push_back(*pr);
    return TRUE;
}

static void PtMouseJumpClose() {
    g_ptOverlayActive = false;
    if (g_ptMjWnd) { DestroyWindow(g_ptMjWnd); g_ptMjWnd = nullptr; }
    if (g_ptMjSnap) { DeleteObject(g_ptMjSnap); g_ptMjSnap = nullptr; }
    g_ptMjMons.clear();
}

static LRESULT CALLBACK PtMouseJumpProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    const int pad = Sc(14), hdr = Sc(34);
    auto canvasRect = [&](RECT cr) -> RECT {
        RECT r = { pad, hdr, cr.right - pad, cr.bottom - pad };
        return r;
    };
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) { PtMouseJumpClose(); return 0; }
        break;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { PtMouseJumpClose(); return 0; }
        if (w >= '1' && w <= '9') {
            size_t idx = (size_t)(w - '1');
            if (idx < g_ptMjMons.size()) {
                RECT mr = g_ptMjMons[idx];
                SetCursorPos((mr.left + mr.right) / 2, (mr.top + mr.bottom) / 2);
                PtMouseJumpClose();
            }
            return 0;
        }
        break;
    case WM_MOUSEMOVE:
        g_ptMjHover = { (short)LOWORD(l), (short)HIWORD(l) };
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_RBUTTONUP:
        PtMouseJumpClose();
        return 0;
    case WM_LBUTTONUP: {
        RECT cr = {}; GetClientRect(h, &cr);
        RECT cv = canvasRect(cr);
        int x = (short)LOWORD(l), y = (short)HIWORD(l);
        int cw = imax(1, cv.right - cv.left), ch = imax(1, cv.bottom - cv.top);
        int vw = imax(1, g_ptMjVirt.right - g_ptMjVirt.left);
        int vh = imax(1, g_ptMjVirt.bottom - g_ptMjVirt.top);
        int sx = g_ptMjVirt.left + (int)((long long)(x - cv.left) * vw / cw);
        int sy = g_ptMjVirt.top  + (int)((long long)(y - cv.top)  * vh / ch);
        sx = imax(g_ptMjVirt.left, imin(g_ptMjVirt.right - 1, sx));
        sy = imax(g_ptMjVirt.top,  imin(g_ptMjVirt.bottom - 1, sy));
        PtMouseJumpClose();
        SetCursorPos(sx, sy);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT cr = {}; GetClientRect(h, &cr);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        RECT cv = canvasRect(cr);
        {
            Gdiplus::Graphics g(mem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            FillRectC(g, RGB(18, 22, 30), 0, 0, cr.right, cr.bottom);
            Gdiplus::Pen bp(Gdiplus::Color(255, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)), (Gdiplus::REAL)Sc(2));
            g.DrawRectangle(&bp, (INT)1, (INT)1, (INT)(cr.right - 2), (INT)(cr.bottom - 2));
            DrawTextC(g, L"Mouse Jump  —  Click anywhere to teleport cursor  |  1-9 jump to monitor  |  Esc cancel",
                      RGB(230, 236, 245), Gdiplus::RectF((Gdiplus::REAL)pad, (Gdiplus::REAL)Sc(8), (Gdiplus::REAL)(cr.right - pad * 2), (Gdiplus::REAL)Sc(22)), 9.5f, true);
        }
        if (g_ptMjSnap) {
            HDC sdc = CreateCompatibleDC(dc);
            HGDIOBJ so = SelectObject(sdc, g_ptMjSnap);
            BITMAP bm = {}; GetObjectW(g_ptMjSnap, sizeof(bm), &bm);
            SetStretchBltMode(mem, HALFTONE);
            StretchBlt(mem, cv.left, cv.top, cv.right - cv.left, cv.bottom - cv.top,
                       sdc, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
            SelectObject(sdc, so);
            DeleteDC(sdc);
        }
        {
            Gdiplus::Graphics g(mem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            int vw = imax(1, g_ptMjVirt.right - g_ptMjVirt.left);
            int vh = imax(1, g_ptMjVirt.bottom - g_ptMjVirt.top);
            int cw = imax(1, cv.right - cv.left), ch = imax(1, cv.bottom - cv.top);
            Gdiplus::Pen mp(Gdiplus::Color(200, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)), (Gdiplus::REAL)Sc(2));
            for (size_t i = 0; i < g_ptMjMons.size(); ++i) {
                const RECT& mr = g_ptMjMons[i];
                int mx = cv.left + (int)((long long)(mr.left - g_ptMjVirt.left) * cw / vw);
                int my = cv.top  + (int)((long long)(mr.top  - g_ptMjVirt.top)  * ch / vh);
                int mw = (int)((long long)(mr.right - mr.left) * cw / vw);
                int mh = (int)((long long)(mr.bottom - mr.top) * ch / vh);
                g.DrawRectangle(&mp, mx, my, mw, mh);
                Gdiplus::SolidBrush badge(Gdiplus::Color(210, 14, 18, 26));
                g.FillRectangle(&badge, mx + Sc(6), my + Sc(6), Sc(24), Sc(22));
                DrawTextC(g, std::to_wstring(i + 1), RGB(255, 255, 255),
                          Gdiplus::RectF((Gdiplus::REAL)(mx + Sc(6)), (Gdiplus::REAL)(my + Sc(6)), (Gdiplus::REAL)Sc(24), (Gdiplus::REAL)Sc(22)), 9.5f, true, Gdiplus::StringAlignmentCenter);
            }
            if (PtInRect(&cv, g_ptMjHover)) {
                Gdiplus::Pen hp(Gdiplus::Color(230, 255, 255, 255), 1.f);
                g.DrawLine(&hp, (INT)cv.left, (INT)g_ptMjHover.y, (INT)cv.right, (INT)g_ptMjHover.y);
                g.DrawLine(&hp, (INT)g_ptMjHover.x, (INT)cv.top, (INT)g_ptMjHover.x, (INT)cv.bottom);
                Gdiplus::SolidBrush dot(Gdiplus::Color(255, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)));
                g.FillEllipse(&dot, (INT)(g_ptMjHover.x - Sc(5)), (INT)(g_ptMjHover.y - Sc(5)), (INT)Sc(10), (INT)Sc(10));
            }
        }
        BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

static void PtMouseJumpStart() {
    PtMouseJumpClose();
    g_ptMjVirt = PtVirtualScreenRect();
    g_ptMjMons.clear();
    EnumDisplayMonitors(nullptr, nullptr, PtMjEnumMon, (LPARAM)&g_ptMjMons);

    int vw = imax(1, g_ptMjVirt.right - g_ptMjVirt.left);
    int vh = imax(1, g_ptMjVirt.bottom - g_ptMjVirt.top);
    int maxW = Sc(760), maxH = Sc(420);
    double sc = imin((double)maxW / vw, (double)maxH / vh);
    if (sc > 0.45) sc = 0.45;
    int tw = imax(Sc(320), (int)(vw * sc));
    int th = imax(Sc(180), (int)(vh * sc));

    HDC sdc = GetDC(nullptr);
    if (sdc) {
        HDC mdc = CreateCompatibleDC(sdc);
        g_ptMjSnap = CreateCompatibleBitmap(sdc, tw, th);
        if (g_ptMjSnap) {
            HGDIOBJ old = SelectObject(mdc, g_ptMjSnap);
            SetStretchBltMode(mdc, HALFTONE);
            StretchBlt(mdc, 0, 0, tw, th, sdc, g_ptMjVirt.left, g_ptMjVirt.top, vw, vh, SRCCOPY);
            SelectObject(mdc, old);
        }
        DeleteDC(mdc);
        ReleaseDC(nullptr, sdc);
    }

    WNDCLASSEXW wc = {}; wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PtMouseJumpProc; wc.hInstance = g_inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    wc.lpszClassName = CLS_PT_MOUSEJUMP;
    RegisterClassExW(&wc);

    int W = tw + Sc(28), H = th + Sc(48);
    int x = (g_scrW - W) / 2, y = (g_scrH - H) / 2;
    g_ptOverlayActive = true;
    g_ptMjWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_PT_MOUSEJUMP, L"Mouse Jump",
                                WS_POPUP | WS_VISIBLE, x, y, W, H, nullptr, nullptr, g_inst, nullptr);
    if (g_ptMjWnd) ForceForeground(g_ptMjWnd);
}

// ============================================================================
// 3. SCREEN RULER (Win+Alt+M — Bounds / Spacing Edge-Scan / Horizontal / Vertical)
// ============================================================================
struct PtRulerSpans {
    int left = 0, right = 0, top = 0, bottom = 0; // distance in pixels from (x,y) to nearest color edge
};

// Pure pixel-buffer edge scanner (BGRA32 top-down), unit-tested directly in --self-test!
static PtRulerSpans PtRulerScanEdges(const DWORD* px, int w, int h, int x, int y, int tol) {
    PtRulerSpans out;
    if (!px || w <= 0 || h <= 0 || x < 0 || y < 0 || x >= w || y >= h) return out;
    auto diffExceeds = [&](DWORD a, DWORD b) -> bool {
        int db = abs((int)(a & 0xFF) - (int)(b & 0xFF));
        int dg = abs((int)((a >> 8) & 0xFF) - (int)((b >> 8) & 0xFF));
        int dr = abs((int)((a >> 16) & 0xFF) - (int)((b >> 16) & 0xFF));
        return dr > tol || dg > tol || db > tol;
    };
    DWORD base = px[(size_t)y * w + x];
    int lx = x; while (lx > 0     && !diffExceeds(base, px[(size_t)y * w + (lx - 1)])) --lx;
    int rx = x; while (rx < w - 1 && !diffExceeds(base, px[(size_t)y * w + (rx + 1)])) ++rx;
    int ty = y; while (ty > 0     && !diffExceeds(base, px[(size_t)(ty - 1) * w + x])) --ty;
    int by = y; while (by < h - 1 && !diffExceeds(base, px[(size_t)(by + 1) * w + x])) ++by;
    out.left   = x - lx;
    out.right  = rx - x;
    out.top    = y - ty;
    out.bottom = by - y;
    return out;
}

static const wchar_t* CLS_PT_RULER = L"StarDesktopPtRuler";
static HWND g_ptRulWnd = nullptr;
static HBITMAP g_ptRulBmp = nullptr;
static DWORD* g_ptRulBits = nullptr;
static int g_ptRulW = 0, g_ptRulH = 0;
static RECT g_ptRulVirt = {};
static int g_ptRulMode = 1; // 0=Bounds, 1=Spacing, 2=Horizontal, 3=Vertical
static int g_ptRulTol = 18;
static bool g_ptRulDrag = false;
static POINT g_ptRulA = {}, g_ptRulCur = {};

static void PtRulerClose() {
    g_ptOverlayActive = false;
    g_ptRulDrag = false;
    if (g_ptRulWnd) { DestroyWindow(g_ptRulWnd); g_ptRulWnd = nullptr; }
    if (g_ptRulBmp) { DeleteObject(g_ptRulBmp); g_ptRulBmp = nullptr; }
    g_ptRulBits = nullptr; g_ptRulW = g_ptRulH = 0;
}

static RECT PtRulerToolbarRect(int W) {
    int tw = Sc(420), th = Sc(38);
    int tx = (W - tw) / 2;
    RECT r = { tx, Sc(14), tx + tw, Sc(14) + th };
    return r;
}

static LRESULT CALLBACK PtRulerProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { PtRulerClose(); return 0; }
        if (w == '1') { g_ptRulMode = 0; g_ptRulDrag = false; InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == '2') { g_ptRulMode = 1; g_ptRulDrag = false; InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == '3') { g_ptRulMode = 2; g_ptRulDrag = false; InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == '4') { g_ptRulMode = 3; g_ptRulDrag = false; InvalidateRect(h, nullptr, FALSE); return 0; }
        break;
    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(w) > 0 ? 4 : -4;
        g_ptRulTol = imax(4, imin(80, g_ptRulTol + d));
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    case WM_RBUTTONUP:
        PtRulerClose();
        return 0;
    case WM_LBUTTONDOWN: {
        POINT p = { (short)LOWORD(l), (short)HIWORD(l) };
        RECT tb = PtRulerToolbarRect(g_ptRulW);
        if (PtInRect(&tb, p)) {
            int btnW = (tb.right - tb.left) / 5;
            int idx = (p.x - tb.left) / imax(1, btnW);
            if (idx >= 0 && idx <= 3) { g_ptRulMode = idx; g_ptRulDrag = false; InvalidateRect(h, nullptr, FALSE); }
            else if (idx == 4) { PtRulerClose(); }
            return 0;
        }
        if (g_ptRulMode == 0) {
            g_ptRulDrag = true; g_ptRulA = p; g_ptRulCur = p;
            SetCapture(h);
        } else {
            PtRulerSpans sp = PtRulerScanEdges(g_ptRulBits, g_ptRulW, g_ptRulH, p.x, p.y, g_ptRulTol);
            int hw = sp.left + sp.right + 1;
            int vh = sp.top + sp.bottom + 1;
            std::wstring txt;
            if (g_ptRulMode == 1) txt = std::to_wstring(hw) + L" x " + std::to_wstring(vh) + L" px";
            else if (g_ptRulMode == 2) txt = std::to_wstring(hw) + L" px";
            else txt = std::to_wstring(vh) + L" px";
            CopyText(h, txt);
            TipShow(L"Screen Ruler", L"Copied measurement: " + txt, 0, false, nullptr, 0, nullptr);
        }
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSEMOVE:
        g_ptRulCur = { (short)LOWORD(l), (short)HIWORD(l) };
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_LBUTTONUP:
        if (g_ptRulDrag) {
            ReleaseCapture();
            g_ptRulDrag = false;
            int bw = abs(g_ptRulCur.x - g_ptRulA.x);
            int bh = abs(g_ptRulCur.y - g_ptRulA.y);
            if (bw > 2 || bh > 2) {
                std::wstring txt = std::to_wstring(bw) + L" x " + std::to_wstring(bh) + L" px";
                CopyText(h, txt);
                TipShow(L"Screen Ruler", L"Copied bounds: " + txt, 0, false, nullptr, 0, nullptr);
            }
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT cr = {}; GetClientRect(h, &cr);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        if (g_ptRulBmp) {
            HDC sdc = CreateCompatibleDC(dc);
            HGDIOBJ so = SelectObject(sdc, g_ptRulBmp);
            BitBlt(mem, 0, 0, cr.right, cr.bottom, sdc, 0, 0, SRCCOPY);
            SelectObject(sdc, so);
            DeleteDC(sdc);
        }
        {
            Gdiplus::Graphics g(mem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            Gdiplus::Pen rp(Gdiplus::Color(245, 255, 72, 72), (Gdiplus::REAL)Sc(2));
            Gdiplus::Pen bp(Gdiplus::Color(245, 64, 196, 255), (Gdiplus::REAL)Sc(2));
            auto drawBadge = [&](int bx, int by, const std::wstring& txt) {
                int bw = Sc(16) + (int)txt.size() * Sc(7);
                int bh = Sc(22);
                if (bx + bw > cr.right - Sc(6)) bx = cr.right - bw - Sc(6);
                if (by + bh > cr.bottom - Sc(6)) by = cr.bottom - bh - Sc(6);
                if (bx < Sc(6)) bx = Sc(6); if (by < Sc(6)) by = Sc(6);
                Gdiplus::SolidBrush bg(Gdiplus::Color(225, 16, 20, 28));
                g.FillRectangle(&bg, bx, by, bw, bh);
                Gdiplus::Pen rim(Gdiplus::Color(220, 255, 96, 96), 1.f);
                g.DrawRectangle(&rim, bx, by, bw, bh);
                DrawTextC(g, txt, RGB(255, 255, 255), Gdiplus::RectF((Gdiplus::REAL)bx, (Gdiplus::REAL)by, (Gdiplus::REAL)bw, (Gdiplus::REAL)bh), 8.5f, true, Gdiplus::StringAlignmentCenter);
            };

            if (g_ptRulMode == 0) {
                // Bounds mode: crosshair + dragged box
                Gdiplus::Pen guide(Gdiplus::Color(120, 255, 255, 255), 1.f);
                g.DrawLine(&guide, (INT)0, (INT)g_ptRulCur.y, (INT)cr.right, (INT)g_ptRulCur.y);
                g.DrawLine(&guide, (INT)g_ptRulCur.x, (INT)0, (INT)g_ptRulCur.x, (INT)cr.bottom);
                if (g_ptRulDrag) {
                    int x1 = imin(g_ptRulA.x, g_ptRulCur.x), y1 = imin(g_ptRulA.y, g_ptRulCur.y);
                    int bw = abs(g_ptRulCur.x - g_ptRulA.x), bh = abs(g_ptRulCur.y - g_ptRulA.y);
                    Gdiplus::SolidBrush shade(Gdiplus::Color(48, 64, 196, 255));
                    g.FillRectangle(&shade, x1, y1, bw, bh);
                    g.DrawRectangle(&bp, x1, y1, bw, bh);
                    int diag = (int)sqrt((double)bw * bw + (double)bh * bh);
                    wchar_t lb[96];
                    swprintf_s(lb, L"%d x %d px  (diag %d)", bw, bh, diag);
                    drawBadge(g_ptRulCur.x + Sc(12), g_ptRulCur.y + Sc(12), lb);
                } else {
                    wchar_t lb[64]; swprintf_s(lb, L"Drag to measure  (%d, %d)", g_ptRulCur.x + g_ptRulVirt.left, g_ptRulCur.y + g_ptRulVirt.top);
                    drawBadge(g_ptRulCur.x + Sc(12), g_ptRulCur.y + Sc(12), lb);
                }
            } else {
                PtRulerSpans sp = PtRulerScanEdges(g_ptRulBits, g_ptRulW, g_ptRulH, g_ptRulCur.x, g_ptRulCur.y, g_ptRulTol);
                int lx = g_ptRulCur.x - sp.left, rx = g_ptRulCur.x + sp.right;
                int ty = g_ptRulCur.y - sp.top,  by = g_ptRulCur.y + sp.bottom;
                if (g_ptRulMode == 1 || g_ptRulMode == 2) {
                    g.DrawLine(&rp, (INT)lx, (INT)g_ptRulCur.y, (INT)rx, (INT)g_ptRulCur.y);
                    g.DrawLine(&rp, (INT)lx, (INT)(g_ptRulCur.y - Sc(7)), (INT)lx, (INT)(g_ptRulCur.y + Sc(7)));
                    g.DrawLine(&rp, (INT)rx, (INT)(g_ptRulCur.y - Sc(7)), (INT)rx, (INT)(g_ptRulCur.y + Sc(7)));
                    drawBadge((lx + rx) / 2 - Sc(26), g_ptRulCur.y - Sc(28), std::to_wstring(rx - lx + 1) + L" px");
                }
                if (g_ptRulMode == 1 || g_ptRulMode == 3) {
                    g.DrawLine(&bp, (INT)g_ptRulCur.x, (INT)ty, (INT)g_ptRulCur.x, (INT)by);
                    g.DrawLine(&bp, (INT)(g_ptRulCur.x - Sc(7)), (INT)ty, (INT)(g_ptRulCur.x + Sc(7)), (INT)ty);
                    g.DrawLine(&bp, (INT)(g_ptRulCur.x - Sc(7)), (INT)by, (INT)(g_ptRulCur.x + Sc(7)), (INT)by);
                    drawBadge(g_ptRulCur.x + Sc(12), (ty + by) / 2 - Sc(11), std::to_wstring(by - ty + 1) + L" px");
                }
            }

            // Floating top toolbar
            RECT tb = PtRulerToolbarRect(cr.right);
            Gdiplus::SolidBrush tbg(Gdiplus::Color(235, 18, 22, 30));
            g.FillRectangle(&tbg, (INT)tb.left, (INT)tb.top, (INT)(tb.right - tb.left), (INT)(tb.bottom - tb.top));
            Gdiplus::Pen trim(Gdiplus::Color(220, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)), 1.5f);
            g.DrawRectangle(&trim, (INT)tb.left, (INT)tb.top, (INT)(tb.right - tb.left), (INT)(tb.bottom - tb.top));
            static const wchar_t* kModes[5] = { L"1 Bounds", L"2 Spacing", L"3 Horiz", L"4 Vert", L"Close (Esc)" };
            int bw = (tb.right - tb.left) / 5;
            for (int i = 0; i < 5; ++i) {
                int bx = tb.left + i * bw;
                if (i == g_ptRulMode) {
                    Gdiplus::SolidBrush hi(Gdiplus::Color(220, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)));
                    g.FillRectangle(&hi, (INT)(bx + 2), (INT)(tb.top + 2), (INT)(bw - 4), (INT)(tb.bottom - tb.top - 4));
                }
                DrawTextC(g, kModes[i], RGB(245, 248, 255),
                          Gdiplus::RectF((Gdiplus::REAL)bx, (Gdiplus::REAL)tb.top, (Gdiplus::REAL)bw, (Gdiplus::REAL)(tb.bottom - tb.top)), 8.5f, i == g_ptRulMode, Gdiplus::StringAlignmentCenter);
            }
            wchar_t tolStr[64]; swprintf_s(tolStr, L"Tolerance: %d (wheel)  |  Click copies", g_ptRulTol);
            drawBadge(tb.left + (tb.right - tb.left) / 2 - Sc(110), tb.bottom + Sc(6), tolStr);
        }
        BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

static void PtRulerStart() {
    PtRulerClose();
    g_ptRulVirt = PtVirtualScreenRect();
    g_ptRulW = g_ptRulVirt.right - g_ptRulVirt.left;
    g_ptRulH = g_ptRulVirt.bottom - g_ptRulVirt.top;

    HDC sdc = GetDC(nullptr);
    if (!sdc) return;
    HDC mdc = CreateCompatibleDC(sdc);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = g_ptRulW;
    bi.bmiHeader.biHeight = -g_ptRulH;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    g_ptRulBmp = CreateDIBSection(mdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    g_ptRulBits = (DWORD*)bits;
    if (g_ptRulBmp) {
        HGDIOBJ old = SelectObject(mdc, g_ptRulBmp);
        BitBlt(mdc, 0, 0, g_ptRulW, g_ptRulH, sdc, g_ptRulVirt.left, g_ptRulVirt.top, SRCCOPY);
        SelectObject(mdc, old);
    }
    DeleteDC(mdc);
    ReleaseDC(nullptr, sdc);

    WNDCLASSEXW wc = {}; wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PtRulerProc; wc.hInstance = g_inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    wc.lpszClassName = CLS_PT_RULER;
    RegisterClassExW(&wc);

    POINT cp = {}; GetCursorPos(&cp);
    g_ptRulCur = { cp.x - g_ptRulVirt.left, cp.y - g_ptRulVirt.top };
    g_ptOverlayActive = true;
    g_ptRulWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_PT_RULER, L"Screen Ruler",
                                 WS_POPUP | WS_VISIBLE, g_ptRulVirt.left, g_ptRulVirt.top, g_ptRulW, g_ptRulH,
                                 nullptr, nullptr, g_inst, nullptr);
    if (g_ptRulWnd) ForceForeground(g_ptRulWnd);
}

// ============================================================================
// 4. ALWAYS ON TOP COLORED BORDER RING (tracks Win+Ctrl+T pinned windows)
// ============================================================================
static const wchar_t* CLS_PT_AOTBORDER = L"StarDesktopPtAotBorder";
struct PtAotEntry {
    HWND target = nullptr;
    HWND border = nullptr;
    RECT lastRc = {};
    bool visible = false;
};
static std::vector<PtAotEntry> g_ptAotList;
static bool g_ptAotClassReg = false;

static RECT PtAotWindowBounds(HWND w) {
    RECT r = {};
    if (SUCCEEDED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r))) &&
        r.right > r.left && r.bottom > r.top)
        return r;
    GetWindowRect(w, &r);
    return r;
}

static void PtAotPaintBorder(HWND bw, int w, int h, int vx, int vy) {
    int th = imax(2, Sc(3));
    PtPresentLayered(bw, vx, vy, w, h, [&](Gdiplus::Graphics& g, int W, int H) {
        Gdiplus::Pen glow(Gdiplus::Color(95, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)), (Gdiplus::REAL)(th + Sc(3)));
        g.DrawRectangle(&glow, th, th, W - th * 2 - 1, H - th * 2 - 1);
        Gdiplus::Pen core(Gdiplus::Color(245, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)), (Gdiplus::REAL)th);
        g.DrawRectangle(&core, th, th, W - th * 2 - 1, H - th * 2 - 1);
    });
}

static LRESULT CALLBACK PtAotBorderProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    return DefWindowProcW(h, m, w, l);
}

static void PtAotSyncWindow(HWND target, bool pinned) {
    for (size_t i = 0; i < g_ptAotList.size(); ) {
        if (g_ptAotList[i].target == target) {
            if (!pinned || !g_ptAotBorderOn) {
                if (g_ptAotList[i].border) DestroyWindow(g_ptAotList[i].border);
                g_ptAotList.erase(g_ptAotList.begin() + i);
                continue;
            }
            PtAotRefreshAll();
            return;
        }
        ++i;
    }
    if (!pinned || !g_ptAotBorderOn || !target || !IsWindow(target)) return;
    if (!g_ptAotClassReg) {
        WNDCLASSEXW wc = {}; wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = PtAotBorderProc; wc.hInstance = g_inst;
        wc.lpszClassName = CLS_PT_AOTBORDER;
        RegisterClassExW(&wc);
        g_ptAotClassReg = true;
    }
    HWND bw = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        CLS_PT_AOTBORDER, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, g_inst, nullptr);
    if (!bw) return;
    PtAotEntry e;
    e.target = target;
    e.border = bw;
    g_ptAotList.push_back(e);
    PtAotRefreshAll();
}

static void PtAotRefreshAll() {
    int pad = Sc(4);
    for (size_t i = 0; i < g_ptAotList.size(); ) {
        PtAotEntry& e = g_ptAotList[i];
        bool stillTop = e.target && IsWindow(e.target) &&
                        ((GetWindowLongPtrW(e.target, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
        if (!g_ptAotBorderOn || !stillTop) {
            if (e.border) DestroyWindow(e.border);
            g_ptAotList.erase(g_ptAotList.begin() + i);
            continue;
        }
        bool show = IsWindowVisible(e.target) && !IsIconic(e.target);
        if (!show) {
            if (e.visible && e.border) { ShowWindow(e.border, SW_HIDE); e.visible = false; }
        } else {
            RECT r = PtAotWindowBounds(e.target);
            RECT br = { r.left - pad, r.top - pad, r.right + pad, r.bottom + pad };
            if (!e.visible || memcmp(&br, &e.lastRc, sizeof(RECT)) != 0) {
                e.lastRc = br;
                PtAotPaintBorder(e.border, br.right - br.left, br.bottom - br.top, br.left, br.top);
                SetWindowPos(e.border, HWND_TOPMOST, br.left, br.top, br.right - br.left, br.bottom - br.top,
                             SWP_NOACTIVATE | SWP_SHOWWINDOW);
                e.visible = true;
            }
        }
        ++i;
    }
}

static void PtAotDestroyAll() {
    for (auto& e : g_ptAotList) if (e.border) DestroyWindow(e.border);
    g_ptAotList.clear();
}

// ============================================================================
// 5. CROP AND LOCK (Win+Ctrl+Shift+T — live cropped DWM thumbnail mini-window)
// ============================================================================
static const wchar_t* CLS_PT_CROPSEL  = L"StarDesktopPtCropSel";
static const wchar_t* CLS_PT_CROPLOCK = L"StarDesktopPtCropLock";

struct PtCropWin {
    HWND wnd = nullptr;
    HWND src = nullptr;
    HTHUMBNAIL thumb = nullptr;
    RECT srcCrop = {};  // relative to source window top-left
    int alpha = 255;
    bool hover = false;
};
static std::vector<PtCropWin> g_ptCrops;
static HWND g_ptCropSelWnd = nullptr;
static HWND g_ptCropTarget = nullptr;
static RECT g_ptCropTargetRc = {};
static bool g_ptCropDrag = false;
static POINT g_ptCropA = {}, g_ptCropB = {};

static PtCropWin* PtCropFind(HWND h) {
    for (auto& c : g_ptCrops) if (c.wnd == h) return &c;
    return nullptr;
}

static void PtCropUpdateThumb(PtCropWin& c) {
    if (!c.wnd || !c.thumb) return;
    RECT cr = {}; GetClientRect(c.wnd, &cr);
    int hdr = Sc(22);
    RECT dst = { 0, hdr, cr.right, cr.bottom };
    if (dst.bottom <= dst.top) return;
    DWM_THUMBNAIL_PROPERTIES p = {};
    p.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_OPACITY | DWM_TNP_VISIBLE;
    p.rcDestination = dst;
    p.rcSource = c.srcCrop;
    p.opacity = 255;
    p.fVisible = TRUE;
    DwmUpdateThumbnailProperties(c.thumb, &p);
}

static void PtCropCloseOne(HWND h) {
    for (size_t i = 0; i < g_ptCrops.size(); ++i) {
        if (g_ptCrops[i].wnd == h) {
            if (g_ptCrops[i].thumb) DwmUnregisterThumbnail(g_ptCrops[i].thumb);
            g_ptCrops.erase(g_ptCrops.begin() + i);
            break;
        }
    }
    if (IsWindow(h)) DestroyWindow(h);
}

static void PtCropDestroyAll() {
    while (!g_ptCrops.empty()) PtCropCloseOne(g_ptCrops.back().wnd);
    if (g_ptCropSelWnd) { DestroyWindow(g_ptCropSelWnd); g_ptCropSelWnd = nullptr; g_ptOverlayActive = false; }
}

static LRESULT CALLBACK PtCropLockProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    PtCropWin* c = PtCropFind(h);
    int hdr = Sc(22);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_SIZE:
        if (c) PtCropUpdateThumb(*c);
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_TIMER:
        if (w == 1 && c) {
            if (!c->src || !IsWindow(c->src)) { PtCropCloseOne(h); return 0; }
            if (!c->thumb) InvalidateRect(h, nullptr, FALSE); // XP / non-DWM GDI fallback repaint
        }
        return 0;
    case WM_NCHITTEST: {
        RECT r = {}; GetWindowRect(h, &r);
        int x = (short)LOWORD(l), y = (short)HIWORD(l);
        int g = Sc(6);
        bool L = x - r.left < g, R = r.right - x < g, T = y - r.top < g, B = r.bottom - y < g;
        if (T && L) return HTTOPLEFT; if (T && R) return HTTOPRIGHT;
        if (B && L) return HTBOTTOMLEFT; if (B && R) return HTBOTTOMRIGHT;
        if (L) return HTLEFT; if (R) return HTRIGHT; if (T) return HTTOP; if (B) return HTBOTTOM;
        // Close button hit in top-right of title strip
        if (y - r.top < hdr && r.right - x < Sc(26)) return HTCLIENT;
        return HTCAPTION;
    }
    case WM_LBUTTONUP: {
        RECT cr = {}; GetClientRect(h, &cr);
        int x = (short)LOWORD(l), y = (short)HIWORD(l);
        if (y < hdr && x >= cr.right - Sc(26)) { PtCropCloseOne(h); return 0; }
        return 0;
    }
    case WM_LBUTTONDBLCLK:
        PtCropCloseOne(h);
        return 0;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { PtCropCloseOne(h); return 0; }
        break;
    case WM_MOUSEWHEEL:
        if (c) {
            c->alpha = imax(90, imin(255, c->alpha + (GET_WHEEL_DELTA_WPARAM(w) > 0 ? 20 : -20)));
            SetLayeredWindowAttributes(h, 0, (BYTE)c->alpha, LWA_ALPHA);
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT cr = {}; GetClientRect(h, &cr);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        {
            Gdiplus::Graphics g(mem);
            FillRectC(g, RGB(18, 22, 30), 0, 0, cr.right, cr.bottom);
            FillRectC(g, RGB(26, 32, 44), 0, 0, cr.right, hdr);
            DrawTextC(g, L"Crop & Lock  (wheel opacity)", RGB(195, 208, 228),
                      Gdiplus::RectF((Gdiplus::REAL)Sc(8), 0.f, (Gdiplus::REAL)(cr.right - Sc(34)), (Gdiplus::REAL)hdr), 8.f, false);
            DrawTextC(g, L"\u00D7", RGB(235, 110, 110),
                      Gdiplus::RectF((Gdiplus::REAL)(cr.right - Sc(26)), 0.f, (Gdiplus::REAL)Sc(24), (Gdiplus::REAL)hdr), 11.f, true, Gdiplus::StringAlignmentCenter);
        }
        // Fallback live copy when DWM thumbnail is unavailable (Windows XP SP3 / classic mode)
        if (c && !c->thumb && c->src && IsWindow(c->src)) {
            HDC sdc = GetWindowDC(c->src);
            if (sdc) {
                SetStretchBltMode(mem, HALFTONE);
                StretchBlt(mem, 0, hdr, cr.right, imax(1, cr.bottom - hdr),
                           sdc, c->srcCrop.left, c->srcCrop.top,
                           imax(1, c->srcCrop.right - c->srcCrop.left),
                           imax(1, c->srcCrop.bottom - c->srcCrop.top), SRCCOPY);
                ReleaseDC(c->src, sdc);
            }
        }
        BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_DESTROY:
        for (size_t i = 0; i < g_ptCrops.size(); ++i) {
            if (g_ptCrops[i].wnd == h) {
                if (g_ptCrops[i].thumb) DwmUnregisterThumbnail(g_ptCrops[i].thumb);
                g_ptCrops.erase(g_ptCrops.begin() + i);
                break;
            }
        }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void PtCropSpawnWindow(HWND src, RECT cropRel, POINT screenPos) {
    if (!src || !IsWindow(src)) return;
    int cw = imax(Sc(120), cropRel.right - cropRel.left);
    int ch = imax(Sc(64),  cropRel.bottom - cropRel.top);
    int hdr = Sc(22);

    WNDCLASSEXW wc = {}; wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PtCropLockProc; wc.hInstance = g_inst;
    wc.style = CS_DBLCLKS;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = CLS_PT_CROPLOCK;
    RegisterClassExW(&wc);

    HWND w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
                             CLS_PT_CROPLOCK, L"Crop & Lock", WS_POPUP | WS_THICKFRAME | WS_VISIBLE,
                             screenPos.x, screenPos.y, cw, ch + hdr, nullptr, nullptr, g_inst, nullptr);
    if (!w) return;
    SetLayeredWindowAttributes(w, 0, 255, LWA_ALPHA);
    PtCropWin entry;
    entry.wnd = w;
    entry.src = src;
    entry.srcCrop = cropRel;
    BOOL dwmOn = FALSE;
    if (SUCCEEDED(DwmIsCompositionEnabled(&dwmOn)) && dwmOn) {
        if (SUCCEEDED(DwmRegisterThumbnail(w, src, &entry.thumb)) && entry.thumb)
            PtCropUpdateThumb(entry);
    }
    g_ptCrops.push_back(entry);
    SetTimer(w, 1, entry.thumb ? 500 : 120, nullptr);
}

static LRESULT CALLBACK PtCropSelProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) {
            g_ptOverlayActive = false; g_ptCropDrag = false;
            DestroyWindow(h); g_ptCropSelWnd = nullptr;
            return 0;
        }
        break;
    case WM_RBUTTONUP:
        g_ptOverlayActive = false; g_ptCropDrag = false;
        DestroyWindow(h); g_ptCropSelWnd = nullptr;
        return 0;
    case WM_LBUTTONDOWN:
        g_ptCropDrag = true;
        g_ptCropA = g_ptCropB = { (short)LOWORD(l), (short)HIWORD(l) };
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_MOUSEMOVE:
        if (g_ptCropDrag) { g_ptCropB = { (short)LOWORD(l), (short)HIWORD(l) }; InvalidateRect(h, nullptr, FALSE); }
        return 0;
    case WM_LBUTTONUP:
        if (g_ptCropDrag) {
            ReleaseCapture(); g_ptCropDrag = false;
            RECT rel = { imin(g_ptCropA.x, g_ptCropB.x), imin(g_ptCropA.y, g_ptCropB.y),
                         imax(g_ptCropA.x, g_ptCropB.x), imax(g_ptCropA.y, g_ptCropB.y) };
            HWND target = g_ptCropTarget;
            POINT sp = { g_ptCropTargetRc.left + rel.left, g_ptCropTargetRc.top + rel.top };
            g_ptOverlayActive = false;
            DestroyWindow(h); g_ptCropSelWnd = nullptr;
            if (rel.right - rel.left >= Sc(24) && rel.bottom - rel.top >= Sc(24))
                PtCropSpawnWindow(target, rel, sp);
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT cr = {}; GetClientRect(h, &cr);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        {
            Gdiplus::Graphics g(mem);
            FillRectC(g, RGB(12, 16, 24), 0, 0, cr.right, cr.bottom);
            Gdiplus::Pen border(Gdiplus::Color(255, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)), (Gdiplus::REAL)Sc(3));
            g.DrawRectangle(&border, (INT)2, (INT)2, (INT)(cr.right - 4), (INT)(cr.bottom - 4));
            DrawTextC(g, L"Crop & Lock: Drag to select the region to pin live  (Esc cancels)", RGB(255, 255, 255),
                      Gdiplus::RectF((Gdiplus::REAL)Sc(12), (Gdiplus::REAL)Sc(10), (Gdiplus::REAL)(cr.right - Sc(24)), (Gdiplus::REAL)Sc(24)), 10.f, true);
            if (g_ptCropDrag) {
                int x1 = imin(g_ptCropA.x, g_ptCropB.x), y1 = imin(g_ptCropA.y, g_ptCropB.y);
                int bw = abs(g_ptCropB.x - g_ptCropA.x), bh = abs(g_ptCropB.y - g_ptCropA.y);
                Gdiplus::SolidBrush sb(Gdiplus::Color(255, 45, 70, 110));
                g.FillRectangle(&sb, x1, y1, bw, bh);
                Gdiplus::Pen sp(Gdiplus::Color(255, 255, 255, 255), (Gdiplus::REAL)Sc(2));
                g.DrawRectangle(&sp, x1, y1, bw, bh);
            }
        }
        BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

static void PtCropLockStart() {
    HWND fg = GetForegroundWindow();
    if (!fg || WinFxOurs(fg) || IsIconic(fg)) {
        TipShow(L"Crop and Lock", L"Focus an application window first, then press Win+Ctrl+Shift+T or :croplock.", 0, false, nullptr, 0, nullptr);
        return;
    }
    RECT wr = {};
    if (!GetWindowRect(fg, &wr) || wr.right - wr.left < 60 || wr.bottom - wr.top < 60) return;
    if (g_ptCropSelWnd) { DestroyWindow(g_ptCropSelWnd); g_ptCropSelWnd = nullptr; }

    g_ptCropTarget = fg;
    g_ptCropTargetRc = wr;
    g_ptCropDrag = false;
    WNDCLASSEXW wc = {}; wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PtCropSelProc; wc.hInstance = g_inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    wc.lpszClassName = CLS_PT_CROPSEL;
    RegisterClassExW(&wc);

    g_ptOverlayActive = true;
    g_ptCropSelWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
                                     CLS_PT_CROPSEL, L"Crop and Lock", WS_POPUP | WS_VISIBLE,
                                     wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top,
                                     nullptr, nullptr, g_inst, nullptr);
    if (g_ptCropSelWnd) {
        SetLayeredWindowAttributes(g_ptCropSelWnd, 0, 145, LWA_ALPHA);
        ForceForeground(g_ptCropSelWnd);
    }
}

// ============================================================================
// 6. ADVANCED PASTE PALETTE (Win+Ctrl+Alt+V plain / Win+Shift+Alt+V palette)
// ============================================================================
// Pure clipboard text transform engine (unit-tested directly in --self-test!)
static std::wstring PtAdvPasteTransform(const std::wstring& src, int mode) {
    if (mode == 0) {
        // Plain text: normalize CRLF, strip zero-width / non-printable controls (keep tab/newline)
        std::wstring out; out.reserve(src.size());
        for (size_t i = 0; i < src.size(); ++i) {
            wchar_t c = src[i];
            if (c == 0x200B || c == 0x200C || c == 0x200D || c == 0xFEFF) continue;
            if (c == L'\r') { if (i + 1 < src.size() && src[i + 1] == L'\n') ++i; out += L"\r\n"; continue; }
            if (c == L'\n') { out += L"\r\n"; continue; }
            if (c == L'\t' || c >= 0x20) out += c;
        }
        return out;
    }
    if (mode == 1) {
        // Single-line trimmed (collapse whitespace & newlines)
        std::wstring out; bool sp = false;
        for (wchar_t c : src) {
            if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n') {
                if (!out.empty()) sp = true;
            } else {
                if (sp) { out += L' '; sp = false; }
                out += c;
            }
        }
        return out;
    }
    if (mode == 2) {
        // Markdown blockquote
        std::wstring out = L"> ";
        for (size_t i = 0; i < src.size(); ++i) {
            wchar_t c = src[i];
            if (c == L'\r') { if (i + 1 < src.size() && src[i + 1] == L'\n') ++i; out += L"\r\n> "; }
            else if (c == L'\n') out += L"\r\n> ";
            else out += c;
        }
        return out;
    }
    if (mode == 3) {
        // Pretty-print JSON (clean zero-dep formatter)
        std::wstring out; int indent = 0; bool inStr = false, esc = false;
        for (wchar_t c : src) {
            if (inStr) {
                out += c;
                if (esc) esc = false;
                else if (c == L'\\') esc = true;
                else if (c == L'"') inStr = false;
                continue;
            }
            if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n') continue;
            if (c == L'"') { inStr = true; out += c; }
            else if (c == L'{' || c == L'[') {
                out += c; out += L"\r\n"; ++indent;
                out.append((size_t)indent * 2, L' ');
            } else if (c == L'}' || c == L']') {
                if (indent > 0) --indent;
                out += L"\r\n"; out.append((size_t)indent * 2, L' '); out += c;
            } else if (c == L',') {
                out += L",\r\n"; out.append((size_t)indent * 2, L' ');
            } else if (c == L':') {
                out += L": ";
            } else {
                out += c;
            }
        }
        return out;
    }
    if (mode == 4) {
        // Fenced Markdown code block
        return L"```\r\n" + PtAdvPasteTransform(src, 0) + L"\r\n```";
    }
    if (mode == 5) {
        // Title Case
        std::wstring out = src;
        bool cap = true;
        for (wchar_t& c : out) {
            if (iswalpha(c)) {
                c = cap ? (wchar_t)towupper(c) : (wchar_t)towlower(c);
                cap = false;
            } else {
                cap = (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == L'-' || c == L'_');
            }
        }
        return out;
    }
    return src;
}

static const wchar_t* CLS_PT_ADVPASTE = L"StarDesktopPtAdvPaste";
static HWND g_ptApWnd = nullptr;
static HWND g_ptApPrevFg = nullptr;
static std::wstring g_ptApClip;
static int g_ptApSel = 0;

static void PtAdvPasteClose() {
    g_ptOverlayActive = false;
    if (g_ptApWnd) { DestroyWindow(g_ptApWnd); g_ptApWnd = nullptr; }
}

static void PtAdvPasteCommit(int mode) {
    std::wstring res = PtAdvPasteTransform(g_ptApClip, mode);
    HWND prev = g_ptApPrevFg;
    PtAdvPasteClose();
    CopyText(g_taskbar, res);
    if (prev && IsWindow(prev)) ForceForeground(prev);
    if (g_taskbar) SetTimer(g_taskbar, 6, 75, nullptr); // reuse existing SendPasteKeys timer!
}

static LRESULT CALLBACK PtAdvPasteProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    static const wchar_t* kApLabels[6] = {
        L"1  Paste as Plain Text",
        L"2  Paste as Single Line (trimmed)",
        L"3  Paste as Markdown Quote (> ...)",
        L"4  Paste as Pretty JSON",
        L"5  Paste as Fenced Code Block (```)",
        L"6  Paste as Title Case"
    };
    const int rowH = Sc(34), topY = Sc(64);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) { PtAdvPasteClose(); return 0; }
        break;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { PtAdvPasteClose(); return 0; }
        if (w == VK_DOWN) { g_ptApSel = (g_ptApSel + 1) % 6; InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == VK_UP)   { g_ptApSel = (g_ptApSel + 5) % 6; InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == VK_RETURN) { PtAdvPasteCommit(g_ptApSel); return 0; }
        if (w >= '1' && w <= '6') { PtAdvPasteCommit((int)(w - '1')); return 0; }
        break;
    case WM_MOUSEMOVE: {
        int y = (short)HIWORD(l);
        int idx = (y - topY) / rowH;
        if (idx >= 0 && idx < 6 && idx != g_ptApSel) { g_ptApSel = idx; InvalidateRect(h, nullptr, FALSE); }
        return 0;
    }
    case WM_LBUTTONUP: {
        int y = (short)HIWORD(l);
        int idx = (y - topY) / rowH;
        if (idx >= 0 && idx < 6) PtAdvPasteCommit(idx);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT cr = {}; GetClientRect(h, &cr);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        {
            Gdiplus::Graphics g(mem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            FillRectC(g, C_PANEL, 0, 0, cr.right, cr.bottom);
            Gdiplus::Pen bp(Gdiplus::Color(230, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)), (Gdiplus::REAL)Sc(2));
            g.DrawRectangle(&bp, (INT)1, (INT)1, (INT)(cr.right - 2), (INT)(cr.bottom - 2));
            DrawTextC(g, L"Advanced Paste", C_TEXT, Gdiplus::RectF((Gdiplus::REAL)Sc(14), (Gdiplus::REAL)Sc(10), (Gdiplus::REAL)(cr.right - Sc(28)), (Gdiplus::REAL)Sc(22)), 11.f, true);
            std::wstring prev = PtAdvPasteTransform(g_ptApClip, 1);
            if (prev.size() > 64) prev = prev.substr(0, 61) + L"...";
            if (prev.empty()) prev = L"(clipboard has no text)";
            DrawTextC(g, prev, C_MUTED, Gdiplus::RectF((Gdiplus::REAL)Sc(14), (Gdiplus::REAL)Sc(34), (Gdiplus::REAL)(cr.right - Sc(28)), (Gdiplus::REAL)Sc(20)), 8.5f, false);
            for (int i = 0; i < 6; ++i) {
                int ry = topY + i * rowH;
                if (i == g_ptApSel) FillRectC(g, C_HOVER, Sc(8), ry + Sc(2), cr.right - Sc(16), rowH - Sc(4));
                DrawTextC(g, kApLabels[i], i == g_ptApSel ? C_ACCENT : C_TEXT,
                          Gdiplus::RectF((Gdiplus::REAL)Sc(16), (Gdiplus::REAL)ry, (Gdiplus::REAL)(cr.right - Sc(32)), (Gdiplus::REAL)rowH), 9.5f, i == g_ptApSel);
            }
        }
        BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

static void PtAdvPasteOpen() {
    PtAdvPasteClose();
    g_ptApPrevFg = GetForegroundWindow();
    g_ptApClip = ClipReadText();
    g_ptApSel = 0;

    WNDCLASSEXW wc = {}; wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PtAdvPasteProc; wc.hInstance = g_inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = CLS_PT_ADVPASTE;
    RegisterClassExW(&wc);

    int W = Sc(380), H = Sc(64 + 6 * 34 + 14);
    int x = (g_scrW - W) / 2, y = (g_scrH - H) / 2;
    g_ptOverlayActive = true;
    g_ptApWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_PT_ADVPASTE, L"Advanced Paste",
                                WS_POPUP | WS_VISIBLE, x, y, W, H, nullptr, nullptr, g_inst, nullptr);
    if (g_ptApWnd) ForceForeground(g_ptApWnd);
}

// ============================================================================
// 7. QUICK ACCENT PICKER (Win+Alt+A / :accent — zero typing interference!)
// ============================================================================
struct PtAccentGroup { wchar_t key; const wchar_t* chars; };
static const PtAccentGroup kPtAccents[] = {
    { L'a', L"\u00E1\u00E0\u00E2\u00E4\u00E3\u00E5\u0101\u00E6" }, // áàâäãåāæ
    { L'e', L"\u00E9\u00E8\u00EA\u00EB\u0113\u0117\u0119\u20AC" }, // éèêëēėę€
    { L'i', L"\u00ED\u00EC\u00EE\u00EF\u012B\u012F" },             // íìîïīį
    { L'o', L"\u00F3\u00F2\u00F4\u00F6\u00F5\u00F8\u014D\u0153" }, // óòôöõøōœ
    { L'u', L"\u00FA\u00F9\u00FB\u00FC\u016B" },                   // úùûüū
    { L'c', L"\u00E7\u0107\u010D\u00A9\u00A2" },                   // çćč©¢
    { L'n', L"\u00F1\u0144" },                                     // ñń
    { L's', L"\u00DF\u015B\u0161\u00A7" },                         // ßśš§
    { L'y', L"\u00FD\u00FF\u00A5" },                               // ýÿ¥
    { L'*', L"\u2014\u2013\u2026\u2022\u00B0\u00B1\u00D7\u00F7\u2122\u00A9\u00AE\u20AC\u00A3\u00A5" }, // —–…•°±×÷™©®€£¥
};

static std::wstring PtAccentCandidates(wchar_t base, bool upper = false) {
    wchar_t low = (wchar_t)towlower(base);
    for (const auto& g : kPtAccents) {
        if (g.key == low) {
            std::wstring s = g.chars;
            if (upper && !s.empty()) CharUpperBuffW(&s[0], (DWORD)s.size());
            return s;
        }
    }
    return kPtAccents[9].chars; // default symbols row
}

static const wchar_t* CLS_PT_ACCENT = L"StarDesktopPtAccent";
static HWND g_ptAcWnd = nullptr;
static HWND g_ptAcPrevFg = nullptr;
static std::wstring g_ptAcChars;
static int g_ptAcSel = 0;

static void PtAccentClose() {
    g_ptOverlayActive = false;
    if (g_ptAcWnd) { DestroyWindow(g_ptAcWnd); g_ptAcWnd = nullptr; }
}

static void PtAccentCommit(int idx) {
    if (idx < 0 || idx >= (int)g_ptAcChars.size()) { PtAccentClose(); return; }
    wchar_t ch = g_ptAcChars[(size_t)idx];
    HWND prev = g_ptAcPrevFg;
    PtAccentClose();
    CopyText(g_taskbar, std::wstring(1, ch));
    if (prev && IsWindow(prev)) {
        ForceForeground(prev);
        PtSendUnicodeChar(ch);
    }
}

static LRESULT CALLBACK PtAccentProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    const int cell = Sc(40), pad = Sc(12), topY = Sc(30);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) { PtAccentClose(); return 0; }
        break;
    case WM_KEYDOWN: {
        int n = (int)g_ptAcChars.size();
        if (w == VK_ESCAPE) { PtAccentClose(); return 0; }
        if (w == VK_RIGHT && n > 0) { g_ptAcSel = (g_ptAcSel + 1) % n; InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == VK_LEFT  && n > 0) { g_ptAcSel = (g_ptAcSel + n - 1) % n; InvalidateRect(h, nullptr, FALSE); return 0; }
        if (w == VK_RETURN && n > 0) { PtAccentCommit(g_ptAcSel); return 0; }
        if (w >= '1' && w <= '9') { int idx = (int)(w - '1'); if (idx < n) PtAccentCommit(idx); return 0; }
        if (w >= 'A' && w <= 'Z') {
            bool sh = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            g_ptAcChars = PtAccentCandidates((wchar_t)w, sh);
            g_ptAcSel = 0;
            int nw = pad * 2 + imax(6, (int)g_ptAcChars.size()) * cell;
            SetWindowPos(h, HWND_TOPMOST, (g_scrW - nw) / 2, Sc(76), nw, Sc(82), SWP_NOACTIVATE);
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        break;
    }
    case WM_MOUSEMOVE: {
        int x = (short)LOWORD(l);
        int idx = (x - pad) / cell;
        if (idx >= 0 && idx < (int)g_ptAcChars.size() && idx != g_ptAcSel) { g_ptAcSel = idx; InvalidateRect(h, nullptr, FALSE); }
        return 0;
    }
    case WM_LBUTTONUP: {
        int x = (short)LOWORD(l);
        int idx = (x - pad) / cell;
        if (idx >= 0 && idx < (int)g_ptAcChars.size()) PtAccentCommit(idx);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT cr = {}; GetClientRect(h, &cr);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        {
            Gdiplus::Graphics g(mem);
            FillRectC(g, C_PANEL, 0, 0, cr.right, cr.bottom);
            Gdiplus::Pen bp(Gdiplus::Color(230, GetRValue(C_ACCENT), GetGValue(C_ACCENT), GetBValue(C_ACCENT)), (Gdiplus::REAL)Sc(2));
            g.DrawRectangle(&bp, (INT)1, (INT)1, (INT)(cr.right - 2), (INT)(cr.bottom - 2));
            DrawTextC(g, L"Quick Accent  —  Type a/e/i/o/u/c/n/s/y  |  Arrows/1-9/Click inserts", C_MUTED,
                      Gdiplus::RectF((Gdiplus::REAL)pad, (Gdiplus::REAL)Sc(6), (Gdiplus::REAL)(cr.right - pad * 2), (Gdiplus::REAL)Sc(20)), 8.f, false);
            for (int i = 0; i < (int)g_ptAcChars.size(); ++i) {
                int cx = pad + i * cell;
                if (i == g_ptAcSel) FillRectC(g, C_ACCENT, cx + Sc(2), topY, cell - Sc(4), Sc(40));
                else FillRectC(g, C_HOVER, cx + Sc(2), topY, cell - Sc(4), Sc(40));
                DrawTextC(g, std::wstring(1, g_ptAcChars[(size_t)i]), i == g_ptAcSel ? RGB(255, 255, 255) : C_TEXT,
                          Gdiplus::RectF((Gdiplus::REAL)cx, (Gdiplus::REAL)topY, (Gdiplus::REAL)cell, (Gdiplus::REAL)Sc(38)), 14.f, true, Gdiplus::StringAlignmentCenter);
            }
        }
        BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

static void PtAccentOpen(wchar_t initial = L'e') {
    PtAccentClose();
    g_ptAcPrevFg = GetForegroundWindow();
    g_ptAcChars = PtAccentCandidates(initial, false);
    g_ptAcSel = 0;

    WNDCLASSEXW wc = {}; wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PtAccentProc; wc.hInstance = g_inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.lpszClassName = CLS_PT_ACCENT;
    RegisterClassExW(&wc);

    int W = Sc(24) + imax(6, (int)g_ptAcChars.size()) * Sc(40);
    int H = Sc(82);
    g_ptOverlayActive = true;
    g_ptAcWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_PT_ACCENT, L"Quick Accent",
                                WS_POPUP | WS_VISIBLE, (g_scrW - W) / 2, Sc(76), W, H,
                                nullptr, nullptr, g_inst, nullptr);
    if (g_ptAcWnd) ForceForeground(g_ptAcWnd);
}

// ============================================================================
// 8. IMAGE RESIZER (PowerToys Image Resizer — pure GDI+ bicubic resizer)
// ============================================================================
struct PtResizeSpec {
    int maxW = 0, maxH = 0;
    int pct = 0; // if > 0, percentage scaling
    std::wstring tag;
    bool valid = false;
};

// Pure spec parser (unit-tested directly in --self-test!)
static PtResizeSpec PtImageParseSpec(const std::wstring& raw) {
    PtResizeSpec s;
    std::wstring v = Lower(Trim(raw));
    if (v.empty() || v == L"medium") { s.maxW = 1366; s.maxH = 768;  s.tag = L"Medium"; s.valid = true; return s; }
    if (v == L"small")               { s.maxW = 854;  s.maxH = 480;  s.tag = L"Small";  s.valid = true; return s; }
    if (v == L"large" || v == L"hd" || v == L"1080p") { s.maxW = 1920; s.maxH = 1080; s.tag = L"Large"; s.valid = true; return s; }
    if (v == L"phone")               { s.maxW = 320;  s.maxH = 568;  s.tag = L"Phone";  s.valid = true; return s; }
    if (v == L"4k" || v == L"uhd")   { s.maxW = 3840; s.maxH = 2160; s.tag = L"4K";     s.valid = true; return s; }
    if (v.back() == L'%') {
        int p = _wtoi(v.substr(0, v.size() - 1).c_str());
        if (p >= 5 && p <= 400) { s.pct = p; s.tag = std::to_wstring(p) + L"pct"; s.valid = true; return s; }
        return s;
    }
    size_t x = v.find(L'x');
    if (x != std::wstring::npos && x > 0 && x + 1 < v.size()) {
        int w = _wtoi(v.substr(0, x).c_str());
        int h = _wtoi(v.substr(x + 1).c_str());
        if (w >= 16 && w <= 16384 && h >= 16 && h <= 16384) {
            s.maxW = w; s.maxH = h;
            s.tag = std::to_wstring(w) + L"x" + std::to_wstring(h);
            s.valid = true;
            return s;
        }
    }
    return s;
}

static bool PtImageResizeFile(const std::wstring& srcPath, const PtResizeSpec& spec, std::wstring& outPath) {
    if (!spec.valid || srcPath.empty()) return false;
    std::wstring ext = Lower(ExtOf(srcPath));
    const wchar_t* mime = L"image/png";
    if (ext == L".jpg" || ext == L".jpeg") mime = L"image/jpeg";
    else if (ext == L".bmp") mime = L"image/bmp";
    else if (ext == L".tif" || ext == L".tiff") mime = L"image/tiff";
    CLSID clsid = {};
    if (!GetEncoderClsid(mime, &clsid)) return false;

    size_t dot = srcPath.find_last_of(L'.');
    size_t sl  = srcPath.find_last_of(L"\\/");
    std::wstring stem = (dot != std::wstring::npos && (sl == std::wstring::npos || dot > sl)) ? srcPath.substr(0, dot) : srcPath;
    outPath = stem + L" (" + spec.tag + L")" + (ext.empty() ? L".png" : ext);

    Gdiplus::Bitmap src(srcPath.c_str());
    if (src.GetLastStatus() != Gdiplus::Ok) return false;
    int sw = (int)src.GetWidth(), sh = (int)src.GetHeight();
    if (sw <= 0 || sh <= 0) return false;
    int dw = sw, dh = sh;
    if (spec.pct > 0) {
        dw = imax(1, sw * spec.pct / 100);
        dh = imax(1, sh * spec.pct / 100);
    } else {
        double sc = imin((double)spec.maxW / sw, (double)spec.maxH / sh);
        if (sc > 1.0) sc = 1.0; // don't upscale beyond target bounds
        dw = imax(1, (int)(sw * sc + 0.5));
        dh = imax(1, (int)(sh * sc + 0.5));
    }
    Gdiplus::Bitmap dst(dw, dh, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics g(&dst);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        g.DrawImage(&src, 0, 0, dw, dh);
    }
    return dst.Save(outPath.c_str(), &clsid, nullptr) == Gdiplus::Ok;
}

// ============================================================================
// 9. HOOK INTEGRATION, PERIODIC TICK, LAUNCHER COMMANDS & CLEANUP
// ============================================================================

// Called from LLKeyProcImpl for Find My Mouse double-tap Left Ctrl and PowerToys Win+ shortcuts
static bool PtHandleKeyHook(UINT vk, bool down, bool up, bool winDown, bool shift, bool ctrl, bool altDown, bool altGr, ULONGLONG now) {
    // 1. Find My Mouse: lone double-tap Left Ctrl (never fires when typing or using Ctrl+<key> or AltGr)
    if (g_ptFindMyMouseOn && !winDown && !altDown && !shift) {
        if (g_ptCtrlTap.OnKey(vk, down, up, altGr, now)) {
            if (g_taskbar) PostMessageW(g_taskbar, WM_APP_PT_FINDMOUSE, 0, 0);
        }
    } else if (down && vk != VK_LCONTROL) {
        g_ptCtrlTap.Reset();
    }
    // Any non-Ctrl key dismisses an active Find My Mouse spotlight cleanly
    if (down && g_ptFmActive && vk != VK_LCONTROL && vk != VK_RCONTROL) {
        g_ptFmFadingOut = true;
        g_ptFmT0 = now;
    }

    // 2. PowerToys Win+ shortcuts (only when Win is genuinely held!)
    if (winDown && down && !altGr && g_taskbar) {
        // Win+Alt+P -> Mouse Pointer Crosshairs
        if (altDown && !ctrl && !shift && vk == 'P') {
            PostMessageW(g_taskbar, WM_APP_PT_CROSSHAIR, 0, 0);
            return true;
        }
        // Win+Alt+M -> Screen Ruler
        if (altDown && !ctrl && !shift && vk == 'M') {
            PostMessageW(g_taskbar, WM_APP_PT_RULER, 0, 0);
            return true;
        }
        // Win+Alt+A -> Quick Accent Picker
        if (altDown && !ctrl && !shift && vk == 'A') {
            PostMessageW(g_taskbar, WM_APP_PT_ACCENT, 0, 0);
            return true;
        }
        // Win+Shift+J -> Mouse Jump
        if (!altDown && !ctrl && shift && vk == 'J') {
            PostMessageW(g_taskbar, WM_APP_PT_MOUSEJUMP, 0, 0);
            return true;
        }
        // Win+Ctrl+Shift+T -> Crop and Lock
        if (!altDown && ctrl && shift && vk == 'T') {
            PostMessageW(g_taskbar, WM_APP_PT_CROPLOCK, 0, 0);
            return true;
        }
        // Win+Ctrl+Alt+V -> Paste as Plain Text (exact PowerToys shortcut)
        if (altDown && ctrl && !shift && vk == 'V') {
            PostMessageW(g_taskbar, WM_APP_PT_ADVPASTE, 1, 0);
            return true;
        }
        // Win+Shift+Alt+V -> Advanced Paste Palette
        if (altDown && !ctrl && shift && vk == 'V') {
            PostMessageW(g_taskbar, WM_APP_PT_ADVPASTE, 0, 0);
            return true;
        }
    }
    return false;
}

// Called from LLMouseProcImpl: handles Grab & Move / Resize and Mouse Click Highlighter
static bool PtHandleMouseHook(WPARAM wp, const MSLLHOOKSTRUCT* m) {
    if (g_ptHighlightOn && m && !(m->flags & LLMHF_INJECTED) && g_taskbar) {
        if (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN) {
            int btn = (wp == WM_LBUTTONDOWN) ? 0 : (wp == WM_RBUTTONDOWN ? 1 : 2);
            PostMessageW(g_taskbar, WM_APP_PT_CLICKRING, (WPARAM)btn, MAKELONG(m->pt.x, m->pt.y));
        }
    }
    return PtGrabHookMouse(wp, m);
}

// Called from BarProcImpl on WM_APP_PT_* messages
static bool PtHandleBarMsg(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_APP_PT_GRAB:       PtGrabApplyAsync(w); return true;
    case WM_APP_PT_FINDMOUSE:  PtFindMouseTrigger(); return true;
    case WM_APP_PT_CLICKRING:  PtHighlightTrigger((int)w, { (short)LOWORD(l), (short)HIWORD(l) }); return true;
    case WM_APP_PT_CROSSHAIR:  PtCrosshairApply(!g_ptCrosshairOn); TipShow(L"Mouse Crosshairs", g_ptCrosshairOn ? L"Mouse Pointer Crosshairs ON (Win+Alt+P to hide)." : L"Mouse Pointer Crosshairs OFF.", 0, false, nullptr, 0, nullptr); return true;
    case WM_APP_PT_RULER:      PtRulerStart(); return true;
    case WM_APP_PT_MOUSEJUMP:  PtMouseJumpStart(); return true;
    case WM_APP_PT_CROPLOCK:   PtCropLockStart(); return true;
    case WM_APP_PT_ADVPASTE:   if (w == 1) PastePlainTextNow(true); else PtAdvPasteOpen(); return true;
    case WM_APP_PT_ACCENT:     PtAccentOpen(L'e'); return true;
    }
    return false;
}

static void PtResetInputState() {
    PtGrabCancel();
    g_ptCtrlTap.Reset();
}

static void PtPeriodicTick() {
    if (!g_ptAotList.empty()) PtAotRefreshAll();
    if (g_ptGrab.mode != 0) {
        bool btn = (g_ptGrab.mode == 1)
            ? ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0)
            : ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0);
        if (!btn) PtGrabCancel();
    }
}

static void PtShutdown() {
    PtGrabCancel();
    PtFindMouseStop();
    if (g_ptFmWnd) { DestroyWindow(g_ptFmWnd); g_ptFmWnd = nullptr; }
    PtHighlightDestroy();
    if (g_ptChWnd) { KillTimer(g_ptChWnd, 1); DestroyWindow(g_ptChWnd); g_ptChWnd = nullptr; }
    PtMouseJumpClose();
    PtRulerClose();
    PtAotDestroyAll();
    PtCropDestroyAll();
    PtAdvPasteClose();
    PtAccentClose();
}

// Launcher command handler (:grabmove, :findmouse, :highlighter, :crosshair, :mousejump,
// :ruler, :croplock, :advpaste, :accent, :imgresize, :aotborder, :peek)
static bool PtHandleLauncherCmd(const std::wstring& n, const std::wstring& a) {
    std::wstring v = Lower(Trim(a));
    if (n == L"grabmove") {
        if (v == L"on" || v == L"1") { g_ptGrabMoveOn = true; RegSetDword(L"GrabMoveOn", 1); }
        else if (v == L"off" || v == L"0") { g_ptGrabMoveOn = false; RegSetDword(L"GrabMoveOn", 0); PtGrabCancel(); }
        else if (v == L"alt") { g_ptGrabMoveOn = true; g_ptGrabMod = 0; RegSetDword(L"GrabMoveOn", 1); RegSetDword(L"GrabMoveMod", 0); }
        else if (v == L"win") { g_ptGrabMoveOn = true; g_ptGrabMod = 1; RegSetDword(L"GrabMoveOn", 1); RegSetDword(L"GrabMoveMod", 1); }
        else if (v == L"both") { g_ptGrabMoveOn = true; g_ptGrabMod = 2; RegSetDword(L"GrabMoveOn", 1); RegSetDword(L"GrabMoveMod", 2); }
        else { g_ptGrabMoveOn = !g_ptGrabMoveOn; RegSetDword(L"GrabMoveOn", g_ptGrabMoveOn ? 1 : 0); if (!g_ptGrabMoveOn) PtGrabCancel(); }
        const wchar_t* modStr = g_ptGrabMod == 0 ? L"Left Alt" : (g_ptGrabMod == 1 ? L"Win" : L"Left Alt or Win");
        TipShow(L"Grab & Move / Resize",
                g_ptGrabMoveOn ? (std::wstring(L"ON — Hold ") + modStr + L" + Left-Drag to move, Right-Drag to resize any window.")
                               : L"Grab & Move / Resize OFF.", 0, false, nullptr, 0, nullptr);
        return true;
    }
    if (n == L"findmouse") {
        if (v == L"on" || v == L"1") { g_ptFindMyMouseOn = true; RegSetDword(L"PtFindMyMouse", 1); }
        else if (v == L"off" || v == L"0") { g_ptFindMyMouseOn = false; RegSetDword(L"PtFindMyMouse", 0); PtFindMouseStop(); }
        else if (v.empty()) { PtFindMouseTrigger(); return true; }
        else { g_ptFindMyMouseOn = !g_ptFindMyMouseOn; RegSetDword(L"PtFindMyMouse", g_ptFindMyMouseOn ? 1 : 0); }
        TipShow(L"Find My Mouse", g_ptFindMyMouseOn ? L"ON — Double-tap Left Ctrl to spotlight cursor." : L"Find My Mouse OFF.", 0, false, nullptr, 0, nullptr);
        return true;
    }
    if (n == L"highlighter") {
        if (v == L"on" || v == L"1") g_ptHighlightOn = true;
        else if (v == L"off" || v == L"0") g_ptHighlightOn = false;
        else g_ptHighlightOn = !g_ptHighlightOn;
        RegSetDword(L"PtMouseHighlight", g_ptHighlightOn ? 1 : 0);
        if (!g_ptHighlightOn) PtHighlightDestroy();
        TipShow(L"Mouse Highlighter", g_ptHighlightOn ? L"ON — Gold (left) and cyan (right) click rings active." : L"Mouse Highlighter OFF.", 0, false, nullptr, 0, nullptr);
        return true;
    }
    if (n == L"crosshair") {
        bool target = (v == L"on" || v == L"1") ? true : ((v == L"off" || v == L"0") ? false : !g_ptCrosshairOn);
        PtCrosshairApply(target);
        TipShow(L"Mouse Crosshairs", g_ptCrosshairOn ? L"ON (Win+Alt+P to toggle)." : L"Mouse Crosshairs OFF.", 0, false, nullptr, 0, nullptr);
        return true;
    }
    if (n == L"mousejump") { PtMouseJumpStart(); return true; }
    if (n == L"ruler" || n == L"measure") { PtRulerStart(); return true; }
    if (n == L"croplock") { PtCropLockStart(); return true; }
    if (n == L"advpaste") { PtAdvPasteOpen(); return true; }
    if (n == L"accent" || n == L"quickaccent") {
        wchar_t ch = v.empty() ? L'e' : v[0];
        PtAccentOpen(ch);
        return true;
    }
    if (n == L"aotborder") {
        if (v == L"on" || v == L"1") g_ptAotBorderOn = true;
        else if (v == L"off" || v == L"0") g_ptAotBorderOn = false;
        else g_ptAotBorderOn = !g_ptAotBorderOn;
        RegSetDword(L"PtAotBorder", g_ptAotBorderOn ? 1 : 0);
        if (!g_ptAotBorderOn) PtAotDestroyAll(); else PtAotRefreshAll();
        TipShow(L"Always On Top Border", g_ptAotBorderOn ? L"Colored border ring ON for Win+Ctrl+T pinned windows." : L"Always On Top border OFF.", 0, false, nullptr, 0, nullptr);
        return true;
    }
    if (n == L"peek") {
        std::wstring p = Trim(a);
        if (p.size() >= 2 && p.front() == L'"' && p.back() == L'"') p = p.substr(1, p.size() - 2);
        if (!p.empty()) QuickLook(p);
        else TipShow(L"Peek", L"Select a desktop icon and press Ctrl+Space (or :peek <file path>).", 0, false, nullptr, 0, nullptr);
        return true;
    }
    if (n == L"imgresize" || n == L"imageresizer") {
        std::wstring rest = Trim(a);
        std::wstring path, specStr = L"medium";
        if (!rest.empty() && rest.front() == L'"') {
            size_t q = rest.find(L'"', 1);
            if (q != std::wstring::npos) { path = rest.substr(1, q - 1); specStr = Trim(rest.substr(q + 1)); }
        } else {
            size_t sp = rest.find_last_of(L' ');
            if (sp != std::wstring::npos) {
                std::wstring maybeSpec = Trim(rest.substr(sp + 1));
                if (PtImageParseSpec(maybeSpec).valid) { path = Trim(rest.substr(0, sp)); specStr = maybeSpec; }
                else path = rest;
            } else path = rest;
        }
        PtResizeSpec spec = PtImageParseSpec(specStr);
        std::wstring outPath;
        if (path.empty() || !spec.valid) {
            TipShow(L"Image Resizer", L"Usage: :imgresize \"C:\\path\\photo.png\" [small|medium|large|phone|4k|1280x720|50%]", 0, false, nullptr, 0, nullptr);
        } else if (PtImageResizeFile(path, spec, outPath)) {
            TipShow(L"Image Resized", L"Saved " + outPath, 0, false, nullptr, 0, nullptr);
        } else {
            TipShow(L"Image Resizer", L"Could not resize \"" + path + L"\" (check path & image format).", 0, false, nullptr, 0, nullptr);
        }
        return true;
    }
    return false;
}
