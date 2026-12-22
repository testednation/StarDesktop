#pragma once
// ---- 4.68.0 Category 2: Floating File Drop Shelf (:shelf), Batch File Renamer (:rename),
//                         Quick Text & Clipboard Diff (:diff), Clipboard Auto-Expire Guard (:clipguard)

// Forward decl for sending shelf files to the NekoDrop/LocalSend Radar (defined in feat_v468_drop.h)
static void DropRadarOpenWithFiles(const std::vector<std::wstring>& files);

// ============================================================================
// 2.1 Floating File Drop Shelf (:shelf) — Yoink-style drag-in / OLE drag-out
// ============================================================================
struct ShelfDropSource : public IDropSource {
    LONG ref = 1;
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDropSource) { *ppv = (IDropSource*)this; AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&ref); }
    STDMETHODIMP_(ULONG) Release() override { ULONG r = (ULONG)InterlockedDecrement(&ref); if (!r) delete this; return r; }
    STDMETHODIMP QueryContinueDrag(BOOL fEsc, DWORD grfKey) override {
        if (fEsc) return DRAGDROP_S_CANCEL;
        if (!(grfKey & MK_LBUTTON)) return DRAGDROP_S_DROP;
        return S_OK;
    }
    STDMETHODIMP GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
};

struct ShelfDataObject : public IDataObject {
    LONG ref = 1;
    std::vector<std::wstring> files;
    explicit ShelfDataObject(const std::vector<std::wstring>& f) : files(f) {}
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDataObject) { *ppv = (IDataObject*)this; AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&ref); }
    STDMETHODIMP_(ULONG) Release() override { ULONG r = (ULONG)InterlockedDecrement(&ref); if (!r) delete this; return r; }
    STDMETHODIMP GetData(FORMATETC* fe, STGMEDIUM* med) override {
        if (!fe || !med) return E_INVALIDARG;
        if (fe->cfFormat != CF_HDROP || !(fe->tymed & TYMED_HGLOBAL)) return DV_E_FORMATETC;
        size_t chars = 1;
        for (const auto& f : files) chars += f.size() + 1;
        HGLOBAL hg = GlobalAlloc(GHND | GMEM_SHARE, sizeof(DROPFILES) + chars * sizeof(wchar_t));
        if (!hg) return E_OUTOFMEMORY;
        BYTE* p = (BYTE*)GlobalLock(hg);
        if (!p) { GlobalFree(hg); return E_OUTOFMEMORY; }
        DROPFILES* df = (DROPFILES*)p;
        df->pFiles = sizeof(DROPFILES); df->fWide = TRUE;
        wchar_t* dst = (wchar_t*)(p + sizeof(DROPFILES));
        for (const auto& f : files) { memcpy(dst, f.c_str(), (f.size() + 1) * sizeof(wchar_t)); dst += f.size() + 1; }
        *dst = 0;
        GlobalUnlock(hg);
        med->tymed = TYMED_HGLOBAL; med->hGlobal = hg; med->pUnkForRelease = nullptr;
        return S_OK;
    }
    STDMETHODIMP GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }
    STDMETHODIMP QueryGetData(FORMATETC* fe) override {
        return (fe && fe->cfFormat == CF_HDROP && (fe->tymed & TYMED_HGLOBAL)) ? S_OK : DV_E_FORMATETC;
    }
    STDMETHODIMP GetCanonicalFormatEtc(FORMATETC*, FORMATETC* out) override { if (out) out->ptd = nullptr; return E_NOTIMPL; }
    STDMETHODIMP SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP EnumFormatEtc(DWORD, IEnumFORMATETC**) override { return E_NOTIMPL; }
    STDMETHODIMP DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
    STDMETHODIMP DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    STDMETHODIMP EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }
};

static const wchar_t* CLS_DROPSHELF = L"StarDesktopDropShelf";
static HWND g_shelfWnd = nullptr;
static std::vector<std::wstring> g_shelfFiles;
static int g_shelfHot = -1;
static POINT g_shelfDown = { 0, 0 };
static bool g_shelfDraggingWin = false;
static int g_shelfDragIdx = -1;

static void ShelfAddFile(const std::wstring& path) {
    if (path.empty()) return;
    for (const auto& e : g_shelfFiles) if (_wcsicmp(e.c_str(), path.c_str()) == 0) return;
    g_shelfFiles.push_back(path);
    if (g_shelfWnd && IsWindow(g_shelfWnd)) InvalidateRect(g_shelfWnd, nullptr, FALSE);
}

static bool ShelfPasteFromClipboard(HWND h) {
    if (!OpenClipboard(h)) return false;
    bool added = false;
    if (IsClipboardFormatAvailable(CF_HDROP)) {
        HANDLE hd = GetClipboardData(CF_HDROP);
        if (hd) {
            UINT n = DragQueryFileW((HDROP)hd, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < n && i < 64; ++i) {
                wchar_t buf[MAX_PATH] = {};
                if (DragQueryFileW((HDROP)hd, i, buf, MAX_PATH)) { ShelfAddFile(buf); added = true; }
            }
        }
    } else if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        HANDLE ht = GetClipboardData(CF_UNICODETEXT);
        if (ht) {
            const wchar_t* p = (const wchar_t*)GlobalLock(ht);
            if (p && p[0]) {
                std::wstring txt(p, wcsnlen(p, 65536));
                GlobalUnlock(ht);
                if (GetFileAttributesW(Trim(txt).c_str()) != INVALID_FILE_ATTRIBUTES) {
                    ShelfAddFile(Trim(txt)); added = true;
                } else {
                    wchar_t td[MAX_PATH] = {}; GetTempPathW(MAX_PATH, td);
                    std::wstring tf = std::wstring(td) + L"StarDrop-" + std::to_wstring(GetTickCount64() % 100000) + L".txt";
                    std::string u8 = StToUtf8(txt);
                    HANDLE f = CreateFileW(tf.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                    if (f != INVALID_HANDLE_VALUE) { DWORD bw = 0; WriteFile(f, u8.data(), (DWORD)u8.size(), &bw, nullptr); CloseHandle(f); ShelfAddFile(tf); added = true; }
                }
            } else GlobalUnlock(ht);
        }
    }
    CloseClipboard();
    return added;
}

static LRESULT CALLBACK DropShelfProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_DROPFILES: {
        HDROP dr = (HDROP)w;
        UINT n = DragQueryFileW(dr, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < n && i < 64; ++i) {
            wchar_t p[MAX_PATH] = {};
            if (DragQueryFileW(dr, i, p, MAX_PATH)) ShelfAddFile(p);
        }
        DragFinish(dr);
        InvalidateRect(h, nullptr, FALSE);
        return 0; }
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { DestroyWindow(h); return 0; }
        if (w == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            if (ShelfPasteFromClipboard(h)) InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        return 0;
    case WM_LBUTTONDOWN: {
        int mx = (short)LOWORD(l), my = (short)HIWORD(l);
        RECT rc; GetClientRect(h, &rc);
        g_shelfDown = { mx, my };
        if (my < 34) {
            if (mx >= rc.right - 28) { DestroyWindow(h); return 0; }
            g_shelfDraggingWin = true; SetCapture(h);
            return 0;
        }
        if (my >= rc.bottom - 38) {
            int bw = (rc.right - 24) / 3;
            int idx = (mx - 10) / imax(1, bw);
            if (idx == 0 && !g_shelfFiles.empty()) { DropRadarOpenWithFiles(g_shelfFiles); }
            else if (idx == 1 && !g_shelfFiles.empty()) { ZipPathAction(g_shelfFiles[0]); }
            else if (idx == 2) { g_shelfFiles.clear(); InvalidateRect(h, nullptr, FALSE); }
            return 0;
        }
        int row = (my - 40) / 32;
        if (row >= 0 && row < (int)g_shelfFiles.size()) {
            if (mx >= rc.right - 28) { g_shelfFiles.erase(g_shelfFiles.begin() + row); InvalidateRect(h, nullptr, FALSE); return 0; }
            g_shelfDragIdx = row; SetCapture(h);
        }
        return 0; }
    case WM_MOUSEMOVE: {
        int mx = (short)LOWORD(l), my = (short)HIWORD(l);
        if (g_shelfDraggingWin && (w & MK_LBUTTON)) {
            POINT sp; GetCursorPos(&sp);
            SetWindowPos(h, HWND_TOPMOST, sp.x - g_shelfDown.x, sp.y - g_shelfDown.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            return 0;
        }
        if (g_shelfDragIdx >= 0 && (w & MK_LBUTTON) && (abs(mx - g_shelfDown.x) > 6 || abs(my - g_shelfDown.y) > 6)) {
            int idx = g_shelfDragIdx; g_shelfDragIdx = -1; ReleaseCapture();
            std::vector<std::wstring> dragList = (GetKeyState(VK_SHIFT) & 0x8000) ? g_shelfFiles : std::vector<std::wstring>{ g_shelfFiles[(size_t)idx] };
            auto* dobj = new ShelfDataObject(dragList);
            auto* dsrc = new ShelfDropSource();
            DWORD eff = 0;
            DoDragDrop(dobj, dsrc, DROPEFFECT_COPY | DROPEFFECT_LINK, &eff);
            dsrc->Release(); dobj->Release();
            return 0;
        }
        int nr = (my >= 40) ? (my - 40) / 32 : -1;
        if (nr >= (int)g_shelfFiles.size()) nr = -1;
        if (nr != g_shelfHot) { g_shelfHot = nr; InvalidateRect(h, nullptr, FALSE); }
        return 0; }
    case WM_LBUTTONUP:
        if (g_shelfDraggingWin) { g_shelfDraggingWin = false; ReleaseCapture(); return 0; }
        if (g_shelfDragIdx >= 0) {
            int idx = g_shelfDragIdx; g_shelfDragIdx = -1; ReleaseCapture();
            if (idx < (int)g_shelfFiles.size()) ShellExecuteW(nullptr, L"open", g_shelfFiles[(size_t)idx].c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        return 0;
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
            DrawTextC(g, L"File Drop Shelf (" + std::to_wstring(g_shelfFiles.size()) + L")", C_TEXT, RectF(12.f, 8.f, (REAL)rc.right - 44.f, 22.f), 10.f, true);
            DrawTextC(g, L"\u2715", C_MUTED, RectF((REAL)(rc.right - 28), 6.f, 22.f, 22.f), 10.f, false, StringAlignmentCenter);
            if (g_shelfFiles.empty()) {
                Pen dp(ToColor(C_MUTED), 1.5f); dp.SetDashStyle(DashStyleDash);
                g.DrawRectangle(&dp, 14, 46, rc.right - 28, rc.bottom - 94);
                DrawTextC(g, L"Drop files here or press Ctrl+V\nDrag any file out into another app\nor click Send to open Drop Radar",
                          C_MUTED, RectF(18.f, 70.f, (REAL)rc.right - 36.f, (REAL)rc.bottom - 130.f), 9.f, false, StringAlignmentCenter);
            } else {
                int maxVis = imax(1, (rc.bottom - 82) / 32);
                for (int i = 0; i < imin(maxVis, (int)g_shelfFiles.size()); ++i) {
                    int ry = 40 + i * 32;
                    if (i == g_shelfHot) FillRectC(g, C_HOVER, 8, ry, rc.right - 16, 28);
                    else FillRectC(g, C_CONTROL, 8, ry, rc.right - 16, 28);
                    DrawTextC(g, FileNameOf(g_shelfFiles[(size_t)i]), C_TEXT, RectF(16.f, (REAL)ry + 4.f, (REAL)rc.right - 48.f, 20.f), 9.f, false);
                    DrawTextC(g, L"\u2715", C_MUTED, RectF((REAL)(rc.right - 28), (REAL)ry + 4.f, 20.f, 20.f), 8.5f, false, StringAlignmentCenter);
                }
            }
            int by = rc.bottom - 34, bw = (rc.right - 28) / 3;
            const wchar_t* lbls[3] = { L"Send Radar", L"ZIP", L"Clear" };
            for (int i = 0; i < 3; ++i) {
                int bx = 10 + i * (bw + 4);
                FillRectC(g, i == 0 ? C_ACCENT : C_CONTROL, bx, by, bw, 26);
                DrawTextC(g, lbls[i], i == 0 ? RGB(16, 20, 28) : C_TEXT, RectF((REAL)bx, (REAL)by, (REAL)bw, 26.f), 8.5f, true, StringAlignmentCenter);
            }
        }
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps); return 0; }
    case WM_NCDESTROY: g_shelfWnd = nullptr; g_shelfDraggingWin = false; g_shelfDragIdx = -1; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void ToggleDropShelf(const std::wstring& initialFile = L"") {
    if (!initialFile.empty()) ShelfAddFile(initialFile);
    if (g_shelfWnd && IsWindow(g_shelfWnd)) {
        if (initialFile.empty()) { DestroyWindow(g_shelfWnd); return; }
        ForceForeground(g_shelfWnd); InvalidateRect(g_shelfWnd, nullptr, FALSE); return;
    }
    WNDCLASSEXW wc = { sizeof(wc), 0, DropShelfProc, 0, 0, g_inst, nullptr, LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, CLS_DROPSHELF, nullptr };
    RegisterClassExW(&wc);
    int w = 276, h = 340;
    g_shelfWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_ACCEPTFILES, CLS_DROPSHELF, L"Drop Shelf",
                                 WS_POPUP | WS_VISIBLE, g_scrW - w - 12, (g_scrH - h) / 2, w, h, nullptr, nullptr, g_inst, nullptr);
    if (g_shelfWnd) { DWORD pref = 2; DwmSetWindowAttribute(g_shelfWnd, 33, &pref, sizeof(pref)); ForceForeground(g_shelfWnd); }
}

// ============================================================================
// 2.2 Batch File Renamer (:rename <folder> | <find> -> <replace>  or  :rename undo)
// ============================================================================
static std::vector<std::pair<std::wstring, std::wstring>> g_lastRenameUndo;

static std::vector<std::pair<std::wstring, std::wstring>> BatchRenamePreview(
    const std::wstring& folder, const std::wstring& findStr, const std::wstring& repStr,
    const std::wstring& prefix = L"", const std::wstring& suffix = L"", bool seqNum = false) {
    std::vector<std::pair<std::wstring, std::wstring>> out;
    if (folder.empty()) return out;
    std::wstring f = folder;
    while (!f.empty() && (f.back() == L'\\' || f.back() == L'/')) f.pop_back();
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((f + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    std::vector<std::wstring> names;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        names.push_back(fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(names.begin(), names.end());
    int idx = 1;
    for (const auto& nm : names) {
        size_t dot = nm.rfind(L'.');
        std::wstring stem = (dot == std::wstring::npos) ? nm : nm.substr(0, dot);
        std::wstring ext  = (dot == std::wstring::npos) ? L"" : nm.substr(dot);
        std::wstring ns = stem;
        if (!findStr.empty()) {
            size_t pos = 0;
            while ((pos = ns.find(findStr, pos)) != std::wstring::npos) {
                ns.replace(pos, findStr.size(), repStr);
                pos += repStr.size();
            }
        }
        ns = prefix + ns + suffix;
        if (seqNum) {
            wchar_t nb[16]; swprintf_s(nb, L"_%03d", idx++);
            ns += nb;
        }
        std::wstring newName = ns + ext;
        if (newName != nm && !ns.empty()) out.push_back({ f + L"\\" + nm, f + L"\\" + newName });
    }
    return out;
}

static int BatchRenameApply(const std::vector<std::pair<std::wstring, std::wstring>>& pairs) {
    g_lastRenameUndo.clear();
    int ok = 0;
    for (const auto& p : pairs) {
        if (MoveFileW(p.first.c_str(), p.second.c_str())) {
            g_lastRenameUndo.push_back({ p.second, p.first });
            ++ok;
        }
    }
    return ok;
}

static int BatchRenameUndo() {
    if (g_lastRenameUndo.empty()) return -1;
    int ok = 0;
    for (int i = (int)g_lastRenameUndo.size() - 1; i >= 0; --i) {
        if (MoveFileW(g_lastRenameUndo[(size_t)i].first.c_str(), g_lastRenameUndo[(size_t)i].second.c_str())) ++ok;
    }
    g_lastRenameUndo.clear();
    return ok;
}

// ============================================================================
// 2.3 Quick Text & Clipboard Diff Viewer (:diff)
// ============================================================================
struct DiffLine { int op; /* 0=same, -1=del, +1=add */ std::wstring text; };

static std::vector<std::wstring> DiffSplitLines(const std::wstring& s) {
    std::vector<std::wstring> out;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t nl = s.find(L'\n', pos);
        std::wstring ln = (nl == std::wstring::npos) ? s.substr(pos) : s.substr(pos, nl - pos);
        if (!ln.empty() && ln.back() == L'\r') ln.pop_back();
        out.push_back(std::move(ln));
        if (nl == std::wstring::npos) break;
        pos = nl + 1;
    }
    return out;
}

static std::vector<DiffLine> ComputeLineDiff(const std::wstring& aText, const std::wstring& bText) {
    auto a = DiffSplitLines(aText), b = DiffSplitLines(bText);
    if (a.size() > 400) a.resize(400);
    if (b.size() > 400) b.resize(400);
    size_t n = a.size(), m = b.size();
    std::vector<int> dp((n + 1) * (m + 1), 0);
    auto at = [&](size_t i, size_t j) -> int& { return dp[i * (m + 1) + j]; };
    for (size_t i = n; i-- > 0;)
        for (size_t j = m; j-- > 0;)
            at(i, j) = (a[i] == b[j]) ? (1 + at(i + 1, j + 1)) : imax(at(i + 1, j), at(i, j + 1));
    std::vector<DiffLine> out;
    size_t i = 0, j = 0;
    while (i < n || j < m) {
        if (i < n && j < m && a[i] == b[j]) { out.push_back({ 0, a[i] }); ++i; ++j; }
        else if (j < m && (i == n || at(i, j + 1) >= at(i + 1, j))) { out.push_back({ 1, b[j] }); ++j; }
        else { out.push_back({ -1, a[i] }); ++i; }
    }
    return out;
}

struct DiffWndState { std::wstring title; std::vector<DiffLine> lines; int scroll = 0, added = 0, removed = 0; };
static const wchar_t* CLS_DIFFVIEW = L"StarDesktopDiffView";

static LRESULT CALLBACK DiffViewProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* st = (DiffWndState*)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { DestroyWindow(h); return 0; }
        if (w == 'C' && st) {
            std::wstring u;
            for (const auto& d : st->lines) u += (d.op > 0 ? L"+ " : (d.op < 0 ? L"- " : L"  ")) + d.text + L"\r\n";
            CopyText(h, u);
            TipShow(L"Diff copied", L"Unified diff copied to clipboard.", 0, false, nullptr, 0, nullptr);
            return 0;
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (st) {
            int d = (GET_WHEEL_DELTA_WPARAM(w) > 0) ? -3 : 3;
            st->scroll = imax(0, imin(imax(0, (int)st->lines.size() - 18), st->scroll + d));
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP: {
        RECT rc; GetClientRect(h, &rc);
        int mx = (short)LOWORD(l), my = (short)HIWORD(l);
        if (my < 36 && mx >= rc.right - 34) DestroyWindow(h);
        return 0; }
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
            if (st) {
                std::wstring hdr = st->title + L"   (+" + std::to_wstring(st->added) + L" / -" + std::to_wstring(st->removed) + L"  ·  C copies · Esc closes)";
                DrawTextC(g, hdr, C_TEXT, RectF(14.f, 10.f, (REAL)rc.right - 52.f, 22.f), 10.f, true);
                DrawTextC(g, L"\u2715", C_MUTED, RectF((REAL)(rc.right - 32), 8.f, 24.f, 22.f), 10.f, false, StringAlignmentCenter);
                int rowH = 20, y = 40;
                for (int i = st->scroll; i < (int)st->lines.size() && y + rowH <= rc.bottom - 8; ++i) {
                    const auto& dl = st->lines[(size_t)i];
                    if (dl.op > 0) FillRectC(g, RGB(24, 62, 38), 8, y, rc.right - 16, rowH);
                    else if (dl.op < 0) FillRectC(g, RGB(74, 28, 32), 8, y, rc.right - 16, rowH);
                    COLORREF tc = (dl.op > 0) ? RGB(150, 245, 175) : (dl.op < 0 ? RGB(255, 160, 165) : C_TEXT);
                    std::wstring pfx = (dl.op > 0) ? L"+ " : (dl.op < 0 ? L"- " : L"  ");
                    DrawTextC(g, pfx + dl.text, tc, RectF(14.f, (REAL)y + 1.f, (REAL)rc.right - 28.f, (REAL)rowH), 9.f, false, StringAlignmentNear, false, L"Consolas");
                    y += rowH;
                }
            }
        }
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps); return 0; }
    case WM_NCDESTROY:
        if (st) { delete st; SetWindowLongPtrW(h, GWLP_USERDATA, 0); }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void ShowDiffViewer(const std::wstring& title, const std::wstring& a, const std::wstring& b) {
    auto* st = new DiffWndState();
    st->title = title;
    st->lines = ComputeLineDiff(a, b);
    for (const auto& d : st->lines) { if (d.op > 0) ++st->added; else if (d.op < 0) ++st->removed; }
    WNDCLASSEXW wc = { sizeof(wc), 0, DiffViewProc, 0, 0, g_inst, nullptr, LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, CLS_DIFFVIEW, nullptr };
    RegisterClassExW(&wc);
    int w = imin(820, g_scrW - 80), h = imin(560, g_scrH - 120);
    HWND wnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_DIFFVIEW, title.c_str(), WS_POPUP | WS_VISIBLE,
                               (g_scrW - w) / 2, (g_scrH - h) / 2, w, h, nullptr, nullptr, g_inst, nullptr);
    if (wnd) { SetWindowLongPtrW(wnd, GWLP_USERDATA, (LONG_PTR)st); DWORD pref = 2; DwmSetWindowAttribute(wnd, 33, &pref, sizeof(pref)); ForceForeground(wnd); InvalidateRect(wnd, nullptr, FALSE); }
    else delete st;
}

// ============================================================================
// 2.4 Clipboard Sensitive-Data Auto-Expire Guard (:clipguard)
// ============================================================================
static bool g_clipAutoExpire = false;
static ULONGLONG g_clipExpireAt = 0;
static std::wstring g_clipExpireValue;

static bool ClipLooksSensitive(const std::wstring& s) {
    std::wstring t = Trim(s);
    if (t.size() < 12 || t.size() > 4096) return false;
    if (t.find(L"-----BEGIN ") != std::wstring::npos) return true;
    if (t.compare(0, 3, L"sk-") == 0 || t.compare(0, 4, L"ghp_") == 0 || t.compare(0, 4, L"AKIA") == 0 ||
        t.compare(0, 4, L"AIza") == 0 || t.compare(0, 7, L"Bearer ") == 0) return true;
    // Luhn check for 13-19 digit credit-card-like numbers
    std::string digits;
    for (wchar_t c : t) {
        if (c >= L'0' && c <= L'9') digits.push_back((char)c);
        else if (c != L' ' && c != L'-') return false;
    }
    if (digits.size() >= 13 && digits.size() <= 19) {
        int sum = 0; bool alt = false;
        for (int i = (int)digits.size() - 1; i >= 0; --i) {
            int n = digits[(size_t)i] - '0';
            if (alt) { n *= 2; if (n > 9) n -= 9; }
            sum += n; alt = !alt;
        }
        if (sum % 10 == 0) return true;
    }
    return false;
}

static void ClipGuardArm(const std::wstring& text) {
    if (!g_clipAutoExpire) return;
    if (ClipLooksSensitive(text)) {
        g_clipExpireValue = text;
        g_clipExpireAt = GetTickCount64() + 30000ULL;
        TipShow(L"Clipboard Privacy Guard", L"Sensitive token/card detected — clipboard will auto-clear in 30s.", 0, false, nullptr, 0, nullptr);
    }
}

static void ClipGuardTick() {
    if (!g_clipExpireAt || GetTickCount64() < g_clipExpireAt) return;
    g_clipExpireAt = 0;
    std::wstring cur = ReadClipboardTextW();
    if (!cur.empty() && cur == g_clipExpireValue) {
        if (OpenClipboard(g_taskbar)) { EmptyClipboard(); CloseClipboard(); }
        for (size_t i = 0; i < g_clips.size(); ++i) {
            if (!g_clips[i].pinned && g_clips[i].text == g_clipExpireValue) {
                g_clips.erase(g_clips.begin() + i); ClipSave(); break;
            }
        }
        TipShow(L"Clipboard auto-cleared", L"Sensitive clipboard entry expired after 30 seconds.", 0, false, nullptr, 0, nullptr);
    }
    g_clipExpireValue.clear();
}
