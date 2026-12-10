#pragma once
// ---- 4.68.0 Category 3: Workflow Macro Chains (:macro), Context Auto-Triggers (:trigger),
//                         Multi-Tab Floating Scratchpad (:pad), Visual Daily Activity Timeline (:timeline)

// Forward decl: dispatches a single StarDesktop colon command like "timer 25m Focus" or "awake 2h"
static bool ExecColonCommand(const std::wstring& cmdLine);

// ============================================================================
// 3.1 Workflow Macro Chains (:macro)
// ============================================================================
static std::vector<std::pair<std::wstring, std::wstring>> g_macros;
static bool g_macrosLoaded = false;

static std::wstring MacrosPath() {
    wchar_t la[MAX_PATH] = {};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH)) return L"";
    std::wstring d = std::wstring(la) + L"\\StarDesktop";
    CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\macros.txt";
}

static void MacrosSave() {
    std::wstring p = MacrosPath(); if (p.empty()) return;
    std::string out;
    for (const auto& kv : g_macros) out += StToUtf8(kv.first) + "\t" + StToUtf8(kv.second) + "\n";
    HANDLE f = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) { DWORD bw = 0; WriteFile(f, out.data(), (DWORD)out.size(), &bw, nullptr); CloseHandle(f); }
}

static void MacrosLoad() {
    if (g_macrosLoaded) return;
    g_macrosLoaded = true;
    g_macros.clear();
    std::wstring p = MacrosPath();
    HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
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
                        std::wstring nm = Trim(StFromUtf8(ln.substr(0, tb)));
                        std::wstring steps = Trim(StFromUtf8(ln.substr(tb + 1)));
                        if (!nm.empty() && !steps.empty()) g_macros.push_back({ nm, steps });
                    }
                    if (nl == std::string::npos) break;
                    pos = nl + 1;
                }
            }
        }
        CloseHandle(f);
    }
    if (g_macros.empty()) {
        g_macros.push_back({ L"focus", L"spotlight on; timer 25m Deep Work; eyebreak on" });
        g_macros.push_back({ L"work",  L"awake 2h; timer 50m Work Sprint; pad" });
        g_macros.push_back({ L"relax", L"spotlight off; awake off; dim 25" });
        MacrosSave();
    }
}

static int MacroExecuteChain(const std::wstring& chain) {
    int ran = 0;
    size_t pos = 0;
    while (pos <= chain.size()) {
        size_t sc = chain.find(L';', pos);
        std::wstring step = Trim((sc == std::wstring::npos) ? chain.substr(pos) : chain.substr(pos, sc - pos));
        if (!step.empty()) {
            if (step.compare(0, 5, L"open ") == 0) {
                ShellExecuteW(nullptr, L"open", Trim(step.substr(5)).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                ++ran;
            } else if (ExecColonCommand(step)) {
                ++ran;
            }
        }
        if (sc == std::wstring::npos) break;
        pos = sc + 1;
    }
    return ran;
}

static bool MacroSet(const std::wstring& name, const std::wstring& chain) {
    MacrosLoad();
    std::wstring nm = Lower(Trim(name)), ch = Trim(chain);
    if (nm.empty() || ch.empty()) return false;
    for (auto& kv : g_macros) if (Lower(kv.first) == nm) { kv.second = ch; MacrosSave(); return true; }
    g_macros.push_back({ nm, ch });
    MacrosSave();
    return true;
}

static bool MacroDelete(const std::wstring& name) {
    MacrosLoad();
    std::wstring nm = Lower(Trim(name));
    for (size_t i = 0; i < g_macros.size(); ++i) {
        if (Lower(g_macros[i].first) == nm) { g_macros.erase(g_macros.begin() + i); MacrosSave(); return true; }
    }
    return false;
}

// ============================================================================
// 3.2 Context Auto-Triggers (:trigger)
// ============================================================================
struct AutoTriggerRule { std::wstring cond, action; bool enabled = true; };
static std::vector<AutoTriggerRule> g_triggers;
static bool g_triggersLoaded = false;
static bool g_triggersOn = false;
static int g_trigLastAc = -1;
static int g_trigLastMons = -1;
static int g_trigLastMin = -1;

static std::wstring TriggersPath() {
    wchar_t la[MAX_PATH] = {};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH)) return L"";
    std::wstring d = std::wstring(la) + L"\\StarDesktop";
    CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\triggers.txt";
}

static void TriggersSave() {
    std::wstring p = TriggersPath(); if (p.empty()) return;
    std::string out;
    for (const auto& r : g_triggers) out += (r.enabled ? "1\t" : "0\t") + StToUtf8(r.cond) + "\t" + StToUtf8(r.action) + "\n";
    HANDLE f = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) { DWORD bw = 0; WriteFile(f, out.data(), (DWORD)out.size(), &bw, nullptr); CloseHandle(f); }
}

static void TriggersLoad() {
    if (g_triggersLoaded) return;
    g_triggersLoaded = true;
    g_triggers.clear();
    std::wstring p = TriggersPath();
    HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        DWORD sz = GetFileSize(f, nullptr);
        if (sz > 0 && sz < 131072) {
            std::string buf(sz, '\0'); DWORD rd = 0;
            if (ReadFile(f, &buf[0], sz, &rd, nullptr)) {
                size_t pos = 0;
                while (pos < rd) {
                    size_t nl = buf.find('\n', pos);
                    std::string ln = (nl == std::string::npos) ? buf.substr(pos, rd - pos) : buf.substr(pos, nl - pos);
                    if (!ln.empty() && ln.back() == '\r') ln.pop_back();
                    size_t t1 = ln.find('\t'), t2 = (t1 == std::string::npos) ? std::string::npos : ln.find('\t', t1 + 1);
                    if (t1 != std::string::npos && t2 != std::string::npos) {
                        AutoTriggerRule r;
                        r.enabled = (ln.substr(0, t1) != "0");
                        r.cond = Trim(StFromUtf8(ln.substr(t1 + 1, t2 - t1 - 1)));
                        r.action = Trim(StFromUtf8(ln.substr(t2 + 1)));
                        if (!r.cond.empty() && !r.action.empty()) g_triggers.push_back(std::move(r));
                    }
                    if (nl == std::string::npos) break;
                    pos = nl + 1;
                }
            }
        }
        CloseHandle(f);
    }
    if (g_triggers.empty()) {
        g_triggers.push_back({ L"battery", L"dim 20", false });
        g_triggers.push_back({ L"ac", L"dim 0", false });
        g_triggers.push_back({ L"time:22:00", L"dim 30", false });
    }
}

static bool TriggerMatchesCond(const std::wstring& cond, const std::wstring& eventKey) {
    return Lower(Trim(cond)) == Lower(Trim(eventKey));
}

static void TriggerFireEvent(const std::wstring& eventKey) {
    if (!g_triggersOn) return;
    TriggersLoad();
    for (const auto& r : g_triggers) {
        if (r.enabled && TriggerMatchesCond(r.cond, eventKey)) {
            MacroExecuteChain(r.action);
            TipShow(L"Auto-Trigger fired", r.cond + L" -> " + r.action, 0, false, nullptr, 0, nullptr);
        }
    }
}

static void TriggersTick() {
    if (!g_triggersOn) return;
    static int sub = 0;
    if (++sub % 5 != 0) return;
    SYSTEM_POWER_STATUS sps = {};
    if (GetSystemPowerStatus(&sps) && sps.ACLineStatus != 255) {
        int ac = sps.ACLineStatus ? 1 : 0;
        if (g_trigLastAc >= 0 && ac != g_trigLastAc) TriggerFireEvent(ac ? L"ac" : L"battery");
        g_trigLastAc = ac;
    }
    int mons = GetSystemMetrics(SM_CMONITORS);
    if (g_trigLastMons > 0 && mons != g_trigLastMons) TriggerFireEvent(mons > g_trigLastMons ? L"mon+" : L"mon-");
    g_trigLastMons = mons;
    SYSTEMTIME st; GetLocalTime(&st);
    int curMin = st.wHour * 60 + st.wMinute;
    if (curMin != g_trigLastMin) {
        g_trigLastMin = curMin;
        wchar_t tb[16]; swprintf_s(tb, L"time:%02d:%02d", st.wHour, st.wMinute);
        TriggerFireEvent(tb);
    }
}

// ============================================================================
// 3.3 Multi-Tab Floating Markdown Scratchpad (:pad)
// ============================================================================
static const wchar_t* CLS_SCRATCHPAD = L"StarDesktopScratchpad";
static HWND g_padWnd = nullptr, g_padEdit = nullptr;
static HFONT g_padFont = nullptr;
static HBRUSH g_padBrush = nullptr;
static int g_padTab = 0;
static const wchar_t* kPadTabs[4] = { L"Quick", L"Work", L"Ideas", L"Scratch" };

static std::wstring PadFilePath(int tab) {
    wchar_t la[MAX_PATH] = {};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH)) return L"";
    std::wstring d = std::wstring(la) + L"\\StarDesktop";
    CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\scratchpad_" + std::to_wstring(imax(0, imin(3, tab))) + L".txt";
}

static std::wstring PadLoadText(int tab) {
    std::wstring p = PadFilePath(tab);
    HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return L"[ ] Welcome to StarDesktop Scratchpad\r\n[ ] Ctrl+T toggles checkboxes  |  Auto-saves on every keystroke\r\n";
    DWORD sz = GetFileSize(f, nullptr);
    std::wstring out;
    if (sz > 0 && sz < 524288) {
        std::string buf(sz, '\0'); DWORD rd = 0;
        if (ReadFile(f, &buf[0], sz, &rd, nullptr)) out = StFromUtf8(buf.substr(0, rd));
    }
    CloseHandle(f);
    return out;
}

static void PadSaveText(int tab, const std::wstring& txt) {
    std::wstring p = PadFilePath(tab); if (p.empty()) return;
    std::string u8 = StToUtf8(txt);
    HANDLE f = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) { DWORD bw = 0; WriteFile(f, u8.data(), (DWORD)u8.size(), &bw, nullptr); CloseHandle(f); }
}

static void PadCountStats(const std::wstring& s, int& words, int& lines, int& chars) {
    words = 0; lines = 1; chars = (int)s.size();
    bool inW = false;
    for (wchar_t c : s) {
        if (c == L'\n') ++lines;
        if (iswspace(c)) inW = false;
        else if (!inW) { inW = true; ++words; }
    }
}

static std::wstring PadGetEditText() {
    if (!g_padEdit) return L"";
    int len = GetWindowTextLengthW(g_padEdit);
    if (len <= 0) return L"";
    std::wstring s((size_t)len, L'\0');
    GetWindowTextW(g_padEdit, &s[0], len + 1);
    return s;
}

static void PadToggleCheckboxCurrentLine() {
    if (!g_padEdit) return;
    DWORD s0 = 0, s1 = 0;
    SendMessageW(g_padEdit, EM_GETSEL, (WPARAM)&s0, (LPARAM)&s1);
    int lineIdx = (int)SendMessageW(g_padEdit, EM_LINEFROMCHAR, (WPARAM)s0, 0);
    int lineStart = (int)SendMessageW(g_padEdit, EM_LINEINDEX, (WPARAM)lineIdx, 0);
    int lineLen = (int)SendMessageW(g_padEdit, EM_LINELENGTH, (WPARAM)lineStart, 0);
    std::wstring all = PadGetEditText();
    if (lineStart < 0 || lineStart > (int)all.size()) return;
    std::wstring ln = all.substr((size_t)lineStart, (size_t)imin(lineLen, (int)all.size() - lineStart));
    std::wstring rep;
    if (ln.compare(0, 4, L"[ ] ") == 0) rep = L"[x] " + ln.substr(4);
    else if (ln.compare(0, 4, L"[x] ") == 0 || ln.compare(0, 4, L"[X] ") == 0) rep = L"[ ] " + ln.substr(4);
    else rep = L"[ ] " + ln;
    SendMessageW(g_padEdit, EM_SETSEL, (WPARAM)lineStart, (LPARAM)(lineStart + lineLen));
    SendMessageW(g_padEdit, EM_REPLACESEL, TRUE, (LPARAM)rep.c_str());
    PadSaveText(g_padTab, PadGetEditText());
}

static WNDPROC g_padEditOrig = nullptr;
static LRESULT CALLBACK PadEditSubProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN) {
        if (w == VK_ESCAPE) { DestroyWindow(GetParent(h)); return 0; }
        if (w == 'T' && (GetKeyState(VK_CONTROL) & 0x8000)) { PadToggleCheckboxCurrentLine(); return 0; }
    }
    return CallWindowProcW(g_padEditOrig, h, m, w, l);
}

static bool g_padDragging = false;
static POINT g_padDragPt = { 0, 0 };

static LRESULT CALLBACK ScratchpadProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_CREATE: {
        RECT rc; GetClientRect(h, &rc);
        g_padEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
                                    10, 68, rc.right - 20, rc.bottom - 98, h, (HMENU)101, g_inst, nullptr);
        g_padFont = CreateFontW(-MulDiv(10, g_dpiY, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Consolas");
        g_padBrush = CreateSolidBrush(C_CONTROL);
        SendMessageW(g_padEdit, WM_SETFONT, (WPARAM)g_padFont, TRUE);
        SendMessageW(g_padEdit, EM_SETLIMITTEXT, 262144, 0);
        g_padEditOrig = (WNDPROC)SetWindowLongPtrW(g_padEdit, GWLP_WNDPROC, (LONG_PTR)PadEditSubProc);
        SetWindowTextW(g_padEdit, PadLoadText(g_padTab).c_str());
        return 0; }
    case WM_CTLCOLOREDIT: {
        HDC d = (HDC)w; SetTextColor(d, C_TEXT); SetBkColor(d, C_CONTROL);
        return (LRESULT)g_padBrush; }
    case WM_COMMAND:
        if (HIWORD(w) == EN_CHANGE && (HWND)l == g_padEdit) {
            PadSaveText(g_padTab, PadGetEditText());
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN: {
        int mx = (short)LOWORD(l), my = (short)HIWORD(l);
        RECT rc; GetClientRect(h, &rc);
        if (my < 34) {
            if (mx >= rc.right - 30) { DestroyWindow(h); return 0; }
            g_padDragging = true; g_padDragPt = { mx, my }; SetCapture(h);
            return 0;
        }
        if (my >= 34 && my < 64) {
            int tw = (rc.right - 20) / 4;
            int nt = (mx - 10) / imax(1, tw);
            if (nt >= 0 && nt < 4 && nt != g_padTab) {
                PadSaveText(g_padTab, PadGetEditText());
                g_padTab = nt;
                SetWindowTextW(g_padEdit, PadLoadText(g_padTab).c_str());
                InvalidateRect(h, nullptr, FALSE);
            }
        }
        return 0; }
    case WM_MOUSEMOVE:
        if (g_padDragging && (w & MK_LBUTTON)) {
            POINT sp; GetCursorPos(&sp);
            SetWindowPos(h, HWND_TOPMOST, sp.x - g_padDragPt.x, sp.y - g_padDragPt.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (g_padDragging) { g_padDragging = false; ReleaseCapture(); }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        {
            Graphics g(mem); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
            FillRectC(g, C_PANEL, 0, 0, rc.right, rc.bottom);
            FillRectC(g, C_ACCENT, 0, 0, rc.right, 3);
            Pen bp(ToColor(C_BORDER), 1.f); g.DrawRectangle(&bp, 0, 0, rc.right - 1, rc.bottom - 1);
            DrawTextC(g, L"Scratchpad  (Auto-Saved)", C_TEXT, RectF(12.f, 8.f, (REAL)rc.right - 48.f, 22.f), 10.f, true);
            DrawTextC(g, L"\u2715", C_MUTED, RectF((REAL)(rc.right - 28), 6.f, 22.f, 22.f), 10.f, false, StringAlignmentCenter);
            int tw = (rc.right - 20) / 4;
            for (int i = 0; i < 4; ++i) {
                int tx = 10 + i * tw;
                FillRectC(g, i == g_padTab ? C_ACCENT : C_CONTROL, tx, 36, tw - 4, 24);
                DrawTextC(g, kPadTabs[i], i == g_padTab ? RGB(16, 20, 28) : C_TEXT, RectF((REAL)tx, 36.f, (REAL)(tw - 4), 24.f), 9.f, true, StringAlignmentCenter);
            }
            int wd = 0, ln = 0, ch = 0;
            PadCountStats(PadGetEditText(), wd, ln, ch);
            wchar_t sb[128]; swprintf_s(sb, L"%d words  ·  %d lines  ·  %d chars   |   Ctrl+T checkbox  ·  Esc close", wd, ln, ch);
            DrawTextC(g, sb, C_MUTED, RectF(12.f, (REAL)(rc.bottom - 24), (REAL)rc.right - 24.f, 18.f), 8.f);
        }
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps); return 0; }
    case WM_NCDESTROY:
        if (g_padFont) { DeleteObject(g_padFont); g_padFont = nullptr; }
        if (g_padBrush) { DeleteObject(g_padBrush); g_padBrush = nullptr; }
        g_padEdit = nullptr; g_padWnd = nullptr; g_padDragging = false;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void ToggleScratchpad() {
    if (g_padWnd && IsWindow(g_padWnd)) { DestroyWindow(g_padWnd); return; }
    WNDCLASSEXW wc = { sizeof(wc), 0, ScratchpadProc, 0, 0, g_inst, nullptr, LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, CLS_SCRATCHPAD, nullptr };
    RegisterClassExW(&wc);
    int w = 520, h = 420;
    g_padWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_SCRATCHPAD, L"Scratchpad", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN,
                               (g_scrW - w) / 2, (g_scrH - h) / 2, w, h, nullptr, nullptr, g_inst, nullptr);
    if (g_padWnd) {
        DWORD pref = 2; DwmSetWindowAttribute(g_padWnd, 33, &pref, sizeof(pref));
        ForceForeground(g_padWnd);
        if (g_padEdit) SetFocus(g_padEdit);
    }
}

// ============================================================================
// 3.4 Visual Daily Activity Timeline (:timeline)
// ============================================================================
static DWORD g_stHourly[24] = {};

static void ScreenTimeBumpHour() {
    SYSTEMTIME st; GetLocalTime(&st);
    if (st.wHour < 24) g_stHourly[st.wHour]++;
}

static std::wstring TimelineExportCsv() {
    std::wstring dst = HomeDirW() + L"\\Desktop\\StarDesktop-Timeline-" + TodayIso() + L".csv";
    std::string csv = "Hour,ActiveSeconds,Formatted\n";
    for (int h = 0; h < 24; ++h) {
        char row[64]; snprintf(row, sizeof(row), "%02d:00,%lu,", h, (unsigned long)g_stHourly[h]);
        csv += row + StToUtf8(ScreenTimeFmt(g_stHourly[h])) + "\n";
    }
    csv += "\nApp,ActiveSeconds,Formatted\n";
    DWORD tot = 0; std::vector<std::pair<std::wstring, DWORD>> ranked;
    ScreenTimeSummary(tot, ranked);
    for (const auto& kv : ranked) csv += StToUtf8(kv.first) + "," + std::to_string(kv.second) + "," + StToUtf8(ScreenTimeFmt(kv.second)) + "\n";
    HANDLE f = CreateFileW(dst.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return L"";
    DWORD bw = 0; WriteFile(f, csv.data(), (DWORD)csv.size(), &bw, nullptr); CloseHandle(f);
    return dst;
}

static const wchar_t* CLS_TIMELINE = L"StarDesktopTimeline";
static HWND g_tlWnd = nullptr;

static LRESULT CALLBACK TimelineProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { DestroyWindow(h); return 0; }
        if (w == 'E') {
            std::wstring p = TimelineExportCsv();
            TipShow(p.empty() ? L"Export failed" : L"Timeline CSV exported", p.empty() ? L"Could not write CSV." : p, 0, false, nullptr, 0, nullptr);
            return 0;
        }
        return 0;
    case WM_LBUTTONUP: {
        RECT rc; GetClientRect(h, &rc);
        int mx = (short)LOWORD(l), my = (short)HIWORD(l);
        if (my < 36 && mx >= rc.right - 34) { DestroyWindow(h); return 0; }
        if (my >= rc.bottom - 38 && mx >= rc.right - 134) {
            std::wstring p = TimelineExportCsv();
            TipShow(p.empty() ? L"Export failed" : L"Timeline CSV exported", p.empty() ? L"Could not write CSV." : p, 0, false, nullptr, 0, nullptr);
            return 0;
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
            DWORD tot = 0; std::vector<std::pair<std::wstring, DWORD>> ranked;
            ScreenTimeSummary(tot, ranked);
            DrawTextC(g, L"Daily Activity Timeline  —  " + TodayIso() + L"  (" + ScreenTimeFmt(tot) + L")",
                      C_TEXT, RectF(16.f, 10.f, (REAL)rc.right - 56.f, 22.f), 10.5f, true);
            DrawTextC(g, L"\u2715", C_MUTED, RectF((REAL)(rc.right - 32), 8.f, 24.f, 22.f), 10.f, false, StringAlignmentCenter);
            int chartX = 18, chartY = 46, chartW = rc.right - 36, chartH = 150;
            FillRectC(g, C_CONTROL, chartX, chartY, chartW, chartH);
            DWORD maxH = 60;
            for (int i = 0; i < 24; ++i) if (g_stHourly[i] > maxH) maxH = g_stHourly[i];
            int barSlot = chartW / 24;
            for (int i = 0; i < 24; ++i) {
                int bh = (int)((ULONGLONG)g_stHourly[i] * (ULONGLONG)(chartH - 26) / maxH);
                int bx = chartX + i * barSlot + 3;
                int bw = imax(6, barSlot - 6);
                if (bh > 0) FillRectC(g, C_ACCENT, bx, chartY + chartH - 20 - bh, bw, bh);
                if (i % 3 == 0) {
                    wchar_t lb[8]; swprintf_s(lb, L"%02d", i);
                    DrawTextC(g, lb, C_MUTED, RectF((REAL)(bx - 2), (REAL)(chartY + chartH - 18), (REAL)(bw + 8), 16.f), 7.5f, false, StringAlignmentCenter);
                }
            }
            int ay = chartY + chartH + 14;
            DrawTextC(g, L"Top Applications Today", C_MUTED, RectF(18.f, (REAL)ay, 300.f, 18.f), 9.f, true);
            ay += 22;
            for (int i = 0; i < imin(6, (int)ranked.size()); ++i) {
                int pct = tot > 0 ? (int)((ranked[(size_t)i].second * 100ULL) / tot) : 0;
                DrawTextC(g, ranked[(size_t)i].first, C_TEXT, RectF(18.f, (REAL)ay, 200.f, 18.f), 9.f);
                int pw = (rc.right - 330) * pct / 100;
                FillRectC(g, C_CONTROL, 224, ay + 4, rc.right - 330, 10);
                FillRectC(g, C_ACCENT, 224, ay + 4, imax(2, pw), 10);
                DrawTextC(g, ScreenTimeFmt(ranked[(size_t)i].second) + L" (" + std::to_wstring(pct) + L"%)",
                          C_MUTED, RectF((REAL)(rc.right - 102), (REAL)ay, 86.f, 18.f), 8.5f, false, StringAlignmentFar);
                ay += 24;
            }
            FillRectC(g, C_ACCENT, rc.right - 130, rc.bottom - 34, 114, 24);
            DrawTextC(g, L"Export CSV (E)", RGB(16, 20, 28), RectF((REAL)(rc.right - 130), (REAL)(rc.bottom - 34), 114.f, 24.f), 8.5f, true, StringAlignmentCenter);
            DrawTextC(g, L"Press Esc to close", C_MUTED, RectF(18.f, (REAL)(rc.bottom - 30), 220.f, 18.f), 8.f);
        }
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps); return 0; }
    case WM_NCDESTROY: g_tlWnd = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void ShowTimelineWindow() {
    if (g_tlWnd && IsWindow(g_tlWnd)) { DestroyWindow(g_tlWnd); return; }
    WNDCLASSEXW wc = { sizeof(wc), 0, TimelineProc, 0, 0, g_inst, nullptr, LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, CLS_TIMELINE, nullptr };
    RegisterClassExW(&wc);
    int w = 640, h = 410;
    g_tlWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_TIMELINE, L"Activity Timeline", WS_POPUP | WS_VISIBLE,
                              (g_scrW - w) / 2, (g_scrH - h) / 2, w, h, nullptr, nullptr, g_inst, nullptr);
    if (g_tlWnd) { DWORD pref = 2; DwmSetWindowAttribute(g_tlWnd, 33, &pref, sizeof(pref)); ForceForeground(g_tlWnd); }
}
