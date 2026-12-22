#pragma once
// ---- 4.78.1: shell flicker fixes + :flicker diagnostic --------------------
// Root causes addressed (see release notes):
//  * the layered taskbar (and secondary bars) re-presented with
//    UpdateLayeredWindow on every 600 ms tick even when the rendered pixels
//    were identical -> DWM recomposition flicker. Present-skip: hash the
//    DIB, skip ULW when unchanged (same pixels, same pos/size).
//  * LayoutTrayChildren issued 4x SetWindowPos on every render, unchanged.
//  * desktop hover/band/drag invalidated the whole screen; now dirty rects.
//  * dim-inactive removed WS_EX_LAYERED (+SWP_FRAMECHANGED) on every
//    foreground restore and re-added it on the next dim -> recomposition
//    flicker on every alt-tab. The layer bit now stays until feature-off/exit.
//  * BarBlurSync re-applied acrylic + ShowWindow unconditionally.
//  * :flicker reports per-window invalidate/paint/present rates (last 10 s),
//    full-vs-rect invalidates and skipped presents, so a persisting flicker
//    can be reported with numbers. :flicker reset clears, :flicker copy copies.

static void TipShow(const std::wstring& title, const std::wstring& text, int anchorX, bool balloon, HICON icon, DWORD kind, const struct TrayIcon* owner);
static void CopyText(HWND owner, const std::wstring& s);
static std::wstring Lower(std::wstring s);
static std::wstring Trim(const std::wstring& s);

// ---- pure helpers (self-tested) -------------------------------------------
static unsigned long long FlickerHashBytes(const unsigned char* p, size_t n) {
    unsigned long long h = 1469598103934665603ull;              // FNV-1a 64
    if (!p) return h;
    // Sample stride for large buffers: full hash up to 1 MB, then every
    // 4th 32-bit pixel (all 4 BGRA bytes per sampled pixel so R/G/A-only
    // changes on 4K bars still flip the hash, never Blue-channel-only).
    if (n <= (1u << 20)) {
        for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
    } else {
        for (size_t i = 0; i + 4 <= n; i += 16) {
            h ^= p[i];     h *= 1099511628211ull;
            h ^= p[i + 1]; h *= 1099511628211ull;
            h ^= p[i + 2]; h *= 1099511628211ull;
            h ^= p[i + 3]; h *= 1099511628211ull;
        }
        for (size_t i = (n >= 16 ? n - 16 : 0); i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
    }
    h ^= (unsigned long long)n; h *= 1099511628211ull;
    return h;
}
struct FlickerPresentCache {
    unsigned long long hash = 0;
    int x = 0, y = 0, w = 0, h = 0;
    bool valid = false;
};
// True when presenting would be a no-op (identical pixels at same rect);
// updates the cache either way.
static bool FlickerPresentUnchanged(FlickerPresentCache& c, const void* bits, size_t bytes,
                                    int x, int y, int w, int h) {
    unsigned long long hh = FlickerHashBytes((const unsigned char*)bits, bytes);
    bool same = c.valid && c.hash == hh && c.x == x && c.y == y && c.w == w && c.h == h;
    c.hash = hh; c.x = x; c.y = y; c.w = w; c.h = h; c.valid = true;
    return same;
}
static bool FlickerRectEq(const RECT& a, const RECT& b) {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}
// Rate per second from a stamp ring (ms ticks) over the trailing window.
static double FlickerRateCalc(const unsigned long long* stamps, int n,
                              unsigned long long now, unsigned long long windowMs) {
    if (!stamps || n <= 0 || windowMs == 0) return 0.0;
    int cnt = 0;
    for (int i = 0; i < n; ++i)
        if (stamps[i] && now >= stamps[i] && now - stamps[i] <= windowMs) ++cnt;
    return cnt * 1000.0 / (double)windowMs;
}
// Alpha churn guard: only touch SetLayeredWindowAttributes on a real change.
static bool FlickerAlphaShouldApply(int curAlpha, int nextAlpha, bool layerKnown) {
    return !layerKnown || curAlpha != nextAlpha;
}

// ---- per-window counters ----------------------------------------------------
struct FlickerWin {
    HWND h = nullptr;
    wchar_t name[64] = {};
    unsigned long long inv = 0, invFull = 0, invRect = 0, erase = 0;
    unsigned long long paints = 0, presents = 0, skipped = 0;
    unsigned long long invStamps[128] = {};
    unsigned long long paintStamps[128] = {};
    int invHead = 0, paintHead = 0;
};
static std::vector<FlickerWin> g_flickerWins;
static FlickerWin* FlickerFind(HWND h, bool create) {
    if (!h) return nullptr;
    for (auto& f : g_flickerWins) if (f.h == h) return &f;
    if (!create) return nullptr;
    if (g_flickerWins.size() >= 96) {           // prune dead windows first
        for (size_t i = 0; i < g_flickerWins.size();) {
            if (!IsWindow(g_flickerWins[i].h)) g_flickerWins.erase(g_flickerWins.begin() + (int)i);
            else ++i;
        }
        if (g_flickerWins.size() >= 96) return nullptr;
    }
    FlickerWin f; f.h = h;
    if (!GetClassNameW(h, f.name, 64)) wcscpy_s(f.name, L"(window)");
    g_flickerWins.push_back(f);
    return &g_flickerWins.back();
}
static void FlickerNoteInvalidate(HWND h, const RECT* r, BOOL erase) {
    FlickerWin* f = FlickerFind(h, true);
    if (!f) return;
    ++f->inv;
    if (r) ++f->invRect; else ++f->invFull;
    if (erase) ++f->erase;
    f->invStamps[f->invHead++ & 127] = GetTickCount64();
}
static void FlickerNotePaint(HWND h) {
    FlickerWin* f = FlickerFind(h, true);
    if (!f) return;
    ++f->paints;
    f->paintStamps[f->paintHead++ & 127] = GetTickCount64();
}
static void FlickerNotePresent(HWND h, bool skipped) {
    FlickerWin* f = FlickerFind(h, true);
    if (!f) return;
    if (skipped) ++f->skipped; else ++f->presents;
}
static std::wstring FlickerReport() {
    unsigned long long now = GetTickCount64();
    struct Row { const FlickerWin* f; double invRate, paintRate; };
    std::vector<Row> rows;
    for (auto& f : g_flickerWins) {
        if (!f.inv && !f.paints && !f.presents && !f.skipped) continue;
        rows.push_back({ &f, FlickerRateCalc(f.invStamps, 128, now, 10000),
                              FlickerRateCalc(f.paintStamps, 128, now, 10000) });
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        return a.invRate + a.paintRate > b.invRate + b.paintRate;
    });
    std::wstring out = L"Repaints per window (rates = last 10 s; totals since start/reset):\r\n";
    if (rows.empty()) out += L"(nothing recorded yet - use the shell for a few seconds, then :flicker again)\r\n";
    wchar_t buf[320];
    int shown = 0;
    for (auto& r : rows) {
        if (++shown > 14) break;
        const FlickerWin& f = *r.f;
        swprintf_s(buf, L"%s: inv %.1f/s paint %.1f/s | inv %llu (full %llu, rect %llu, erase %llu) paint %llu present %llu skipped-identical %llu\r\n",
                   f.name, r.invRate, r.paintRate, f.inv, f.invFull, f.invRect, f.erase,
                   f.paints, f.presents, f.skipped);
        out += buf;
    }
    out += L"Healthy idle: taskbar/desktop inv+paint near 0/s. Report these numbers if flicker persists.";
    return out;
}
static void FlickerCommand(const std::wstring& argIn) {
    std::wstring a = Lower(Trim(argIn));
    if (a == L"reset" || a == L"clear") {
        g_flickerWins.clear();
        TipShow(L"Flicker diagnostic", L"Counters reset. Use the shell, then run :flicker.", 0, false, nullptr, 0, nullptr);
        return;
    }
    std::wstring rep = FlickerReport();
    CopyText(g_taskbar, rep);
    TipShow(L"Flicker diagnostic (copied to clipboard)", rep, 0, false, nullptr, 0, nullptr);
}
static bool SelfTest4781Flicker(std::wstring& detail) {
    bool ok = true;
    unsigned char a[64], b[64];
    for (int i = 0; i < 64; ++i) a[i] = b[i] = (unsigned char)(i * 7 + 1);
    ok = ok && FlickerHashBytes(a, 64) == FlickerHashBytes(b, 64);
    b[40] ^= 0xFF;
    ok = ok && FlickerHashBytes(a, 64) != FlickerHashBytes(b, 64);
    FlickerPresentCache c;
    ok = ok && !FlickerPresentUnchanged(c, a, 64, 0, 0, 8, 2);   // first: present
    ok = ok && FlickerPresentUnchanged(c, a, 64, 0, 0, 8, 2);    // identical: skip
    ok = ok && !FlickerPresentUnchanged(c, b, 64, 0, 0, 8, 2);   // changed pixel
    ok = ok && !FlickerPresentUnchanged(c, b, 64, 0, 1, 8, 2);   // moved
    ok = ok && FlickerPresentUnchanged(c, b, 64, 0, 1, 8, 2);
    unsigned long long stamps[4] = { 1000, 3000, 5000, 0 };
    double rate = FlickerRateCalc(stamps, 4, 11001, 10000);      // 2 in window -> 0.2/s (1000 stamp just aged out)
    ok = ok && rate > 0.19 && rate < 0.21;
    ok = ok && FlickerRateCalc(stamps, 4, 100000, 10000) == 0.0;
    RECT r1 = { 0, 0, 10, 10 }, r2 = { 0, 0, 10, 10 }, r3 = { 0, 0, 11, 10 };
    ok = ok && FlickerRectEq(r1, r2) && !FlickerRectEq(r1, r3);
    ok = ok && !FlickerAlphaShouldApply(191, 191, true);
    ok = ok && FlickerAlphaShouldApply(191, 255, true);
    ok = ok && FlickerAlphaShouldApply(191, 191, false);
    // 4.82.1: >1MB DIBs must still hash R/G/A channels (not Blue-channel-only stride)
    {
        std::vector<unsigned char> big(1200000, 0x22);
        unsigned long long h1 = FlickerHashBytes(big.data(), big.size());
        big[16 + 2] ^= 0x55;   // Red channel of pixel 4
        unsigned long long h2 = FlickerHashBytes(big.data(), big.size());
        ok = ok && (h1 != h2);
    }
    detail = ok ? L"hash/present-skip/rate/rect/alpha guards ok" : L"FAILED";
    return ok;
}
