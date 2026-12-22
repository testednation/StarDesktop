#pragma once
// ---- 4.79.0: taskbar drag & drop, complete ----------------------------------
// Included from main.cpp right after PinPath/UnpinIndex/MovePin, where the pin
// list, button layout (LayoutBtns), right-side zones (RightHit) and the
// virtual-desktop strip (VdHit) are all already defined. The OLE IDropTarget
// itself (BarDrop) stays in main.cpp; this header holds the shared state, the
// pure hit-test / insertion / dedupe helpers (self-tested), the long-path and
// Shell-IDList path extraction, and the pin-at-position operation.
//
// Semantics (beginner-first, same on the main bar and secondary bars):
//   drop ON a program button  -> that program's shell drop target (open-with)
//   drop ON a folder button   -> copy/move into the folder (shell dialogs)
//   drop ON a menu button     -> the files become items of that menu
//   drop on empty space, between buttons, or on a button that cannot accept
//   files                     -> pin at that position (insertion marker)
//   drop on Start / desktop strip / tray / clock / show-desktop / chevron
//                             -> no-drop (those are controls, not the pin strip)
//   already-pinned file on empty space -> the existing pin flashes; no duplicate

// Shared drag preview state. g_dropBtn is the g_btns index under the drag
// (highlight); g_dropBar is the bar window the preview belongs to (main or a
// secondary bar); g_dropInsertX >= 0 paints the insertion marker at that
// client x on g_dropBar; g_dropFlashPin flashes an already-pinned button.
static int g_dropBtn = -1;
static HWND g_dropBar = nullptr;
static int g_dropInsertPin = -1;
static int g_dropInsertX = -1;
static int g_dropFlashPin = -1;
static ULONGLONG g_dropFlashUntil = 0;
static HWND g_barDropActiveBar = nullptr;   // bar a drag is currently over (auto-hide keeps it revealed)
static bool g_dropInternal = false;         // preview came from a desktop-icon drag, not OLE

static void DropPreviewSet(HWND bar, int btn, int insertPin, int insertX, int flashPin) {
    ULONGLONG now = GetTickCount64();
    int nextFlash = g_dropFlashPin;
    ULONGLONG nextUntil = g_dropFlashUntil;
    if (flashPin >= 0) { nextFlash = flashPin; nextUntil = now + 350; }
    else if (nextFlash >= 0 && now >= nextUntil) nextFlash = -1;
    bool changed = bar != g_dropBar || btn != g_dropBtn || insertPin != g_dropInsertPin ||
                   insertX != g_dropInsertX || nextFlash != g_dropFlashPin;
    g_dropBar = bar; g_dropBtn = btn; g_dropInsertPin = insertPin; g_dropInsertX = insertX;
    g_dropFlashPin = nextFlash; g_dropFlashUntil = nextUntil;
    if (changed) InvalidateBar();
}
static void DropPreviewClear() {
    bool changed = g_dropBar || g_dropBtn != -1 || g_dropInsertX != -1;
    g_dropBar = nullptr; g_dropBtn = -1; g_dropInsertPin = -1; g_dropInsertX = -1; g_dropInternal = false;
    if (changed) InvalidateBar();
}
static void DropFlashPin(int pin) {         // "already pinned": blink that button for a moment
    if (pin < 0) return;
    g_dropFlashPin = pin; g_dropFlashUntil = GetTickCount64() + 1400;
    InvalidateBar();
}

// ---- pure helpers (no globals; exercised by the self-test) -------------------
struct DropBtnGeom { RECT rc; int pin; };   // pin = index into g_pins, -1 = running-only button

// Where a drop at x inserts into the pin list: before the first visible pin
// button whose centre is right of x, else appended. On a secondary bar only
// running pinned buttons are visible, so the position is relative to those.
static int DropInsertIndexForX(const std::vector<DropBtnGeom>& btns, int x, int pinCount) {
    for (const auto& b : btns) {
        if (b.pin < 0) continue;
        if (x < (b.rc.left + b.rc.right) / 2) return b.pin;
    }
    return pinCount;
}
// Client x for the insertion marker for insertPin (fallback when no pin
// button is visible to anchor to, e.g. an empty pin list).
static int DropInsertMarkerX(const std::vector<DropBtnGeom>& btns, int insertPin, int pinCount, int fallbackX) {
    const DropBtnGeom* lastPin = nullptr;
    for (const auto& b : btns) {
        if (b.pin < 0) continue;
        if (b.pin == insertPin) return b.rc.left > 0 ? b.rc.left - 1 : b.rc.left;
        if (b.pin > insertPin) return b.rc.left > 0 ? b.rc.left - 1 : b.rc.left;
        lastPin = &b;
    }
    if (insertPin >= pinCount && lastPin) return lastPin->rc.right + 1;
    return fallbackX;
}
// Keep order, drop case-insensitive duplicates within the drop and against
// the existing pin launch strings.
static std::vector<std::wstring> DropDedupePaths(const std::vector<std::wstring>& in,
                                                 const std::vector<std::wstring>& existing) {
    std::vector<std::wstring> out, seen;
    for (const auto& e : existing) seen.push_back(Lower(e));
    for (const auto& p : in) {
        if (p.empty()) continue;
        std::wstring lp = Lower(p);
        bool dup = false;
        for (const auto& s : seen) if (s == lp) { dup = true; break; }
        if (dup) continue;
        seen.push_back(lp);
        out.push_back(p);
    }
    return out;
}

// ---- path extraction: long paths + Shell IDList ------------------------------
// CF_HDROP with a per-file dynamic buffer (DragQueryFileW reports the length
// first), so paths longer than MAX_PATH survive intact.
static std::vector<std::wstring> PathsFromHDrop(HDROP dr) {
    std::vector<std::wstring> out;
    if (!dr) return out;
    UINT n = DragQueryFileW(dr, 0xFFFFFFFF, nullptr, 0);
    for (UINT i = 0; i < n; ++i) {
        UINT len = DragQueryFileW(dr, i, nullptr, 0);          // characters, not counting the null
        if (!len) continue;
        std::vector<wchar_t> buf((size_t)len + 1, 0);
        if (DragQueryFileW(dr, i, buf.data(), len + 1) && buf[0]) out.push_back(buf.data());
    }
    return out;
}
// Filesystem path of a PIDL at any length (SHGetPathFromIDListExW when the
// OS offers it, growing buffers; the classic MAX_PATH call as fallback).
// Virtual items with no filesystem path return empty.
static std::wstring PathFromPidlLong(PCIDLIST_ABSOLUTE pidl) {
    if (!pidl) return L"";
    typedef BOOL (WINAPI* PFN_Ex)(PCIDLIST_ABSOLUTE, PWSTR, DWORD, DWORD);
    static PFN_Ex pfn = (PFN_Ex)GetProcAddress(GetModuleHandleW(L"shell32.dll"), "SHGetPathFromIDListEx");
    if (pfn) {
        for (DWORD cap : { 1024u, 4096u, 16384u, 32768u }) {
            std::vector<wchar_t> buf(cap, 0);
            if (pfn(pidl, buf.data(), cap, 0) && buf[0]) return buf.data();
        }
        return L"";
    }
    wchar_t buf[MAX_PATH] = {};
    if (SHGetPathFromIDListW(pidl, buf) && buf[0]) return buf;
    return L"";
}
// CFSTR_SHELLIDLIST ("Shell IDList Array"): a CIDA block - parent PIDL plus
// one child PIDL per item. Bounds-checked; items with no filesystem path
// (virtual shell objects) are skipped, never faked into a pin.
static std::vector<std::wstring> PathsFromShellIdListData(const void* data, size_t bytes) {
    std::vector<std::wstring> out;
    if (!data || bytes < sizeof(UINT) * 2) return out;
    const BYTE* base = (const BYTE*)data;
    UINT cidl = *(const UINT*)base;
    if (cidl > 4096 || bytes < sizeof(UINT) * (size_t)(cidl + 2)) return out;
    auto pidlAt = [&](UINT off) -> PCIDLIST_ABSOLUTE {
        if (off >= bytes) return nullptr;
        // walk the item IDs to prove the PIDL terminates inside the block
        size_t p = off;
        for (;;) {
            if (p + sizeof(USHORT) > bytes) return nullptr;
            USHORT cb = *(const USHORT*)(base + p);
            if (cb == 0) break;
            if (cb < sizeof(USHORT) || p + cb > bytes) return nullptr;
            p += cb;
        }
        return (PCIDLIST_ABSOLUTE)(base + off);
    };
    const UINT* aoffset = (const UINT*)(base + sizeof(UINT));
    PCIDLIST_ABSOLUTE parent = pidlAt(aoffset[0]);
    if (!parent) return out;
    for (UINT i = 0; i < cidl; ++i) {
        PCIDLIST_ABSOLUTE child = pidlAt(aoffset[i + 1]);
        if (!child) continue;
        PIDLIST_ABSOLUTE full = ILCombine(parent, child);
        if (!full) continue;
        std::wstring p = PathFromPidlLong(full);
        ILFree(full);
        if (!p.empty()) out.push_back(p);
    }
    return out;
}

// ---- pin at a position --------------------------------------------------------
static int FindPinIndex(const std::wstring& path) {
    std::wstring lp = Lower(path);
    for (size_t i = 0; i < g_pins.size(); ++i) if (Lower(g_pins[i].launch) == lp) return (int)i;
    return -1;
}
struct PinInsertResult { int inserted = 0; int alreadyPin = -1; };
// Insert every pinnable, not-already-pinned path at insertPin, in drop order.
// If nothing was inserted because everything was already pinned, the first
// existing pin flashes so the drop is never a silent no-op.
// Core insertion on an explicit pin list (the self-test drives this directly,
// so it never touches the registry).
static PinInsertResult PinInsertInto(std::vector<Pin>& pins, const std::vector<std::wstring>& paths, int insertPin) {
    PinInsertResult r;
    std::vector<std::wstring> existing;
    for (const auto& p : pins) existing.push_back(p.launch);
    std::vector<std::wstring> fresh;
    for (const auto& p : DropDedupePaths(paths, existing)) if (IsPinnable(p)) fresh.push_back(p);
    if (fresh.empty()) {
        for (const auto& p : paths) {
            std::wstring lp = Lower(p);
            for (size_t i = 0; i < pins.size(); ++i)
                if (Lower(pins[i].launch) == lp) { r.alreadyPin = (int)i; break; }
            if (r.alreadyPin >= 0) break;
        }
        return r;
    }
    int at = insertPin < 0 ? 0 : (insertPin > (int)pins.size() ? (int)pins.size() : insertPin);
    for (size_t i = 0; i < fresh.size(); ++i) {
        Pin pn; pn.launch = fresh[i]; pn.exe = PinExeFor(fresh[i]);
        pins.insert(pins.begin() + at + (int)i, pn);
    }
    r.inserted = (int)fresh.size();
    return r;
}
static PinInsertResult PinPathsAt(const std::vector<std::wstring>& paths, int insertPin) {
    PinInsertResult r = PinInsertInto(g_pins, paths, insertPin);
    if (r.inserted > 0) { SavePins(); RefreshTasks(); InvalidateBar(); }
    else if (r.alreadyPin >= 0) DropFlashPin(r.alreadyPin);
    return r;
}

// ---- main-bar hit test ---------------------------------------------------------
enum DropZone { DZ_NONE = 0, DZ_BUTTON = 1, DZ_PIN = 2 };
struct DropHit { DropZone zone = DZ_NONE; int btn = -1; int insertPin = -1; int markerX = -1; };

static std::vector<DropBtnGeom> MainDropGeoms() {
    std::vector<DropBtnGeom> g;
    for (const auto& b : g_btns) if (!b.over && b.rc.right > b.rc.left) g.push_back({ b.rc, b.pin });
    return g;
}
// Client coordinates on the main bar. Uses the real Start rect (centred
// layout included), checks y is inside the bar, and treats Start, the
// desktop strip, tray/clock/indicators, show-desktop and the overflow
// chevron as no-drop controls.
static DropHit DropHitMainBar(POINT p, int barW) {
    DropHit hit;
    if (p.y < 0 || p.y >= TASKBAR_H || p.x < 0 || p.x >= barW) return hit;
    if (p.x >= g_startRect.left && p.x < g_startRect.right) return hit;          // Start button
    if (VdHit(p.x, p.y) >= 0) return hit;                                        // desktop strip
    if (p.x >= barW - SHOWD_W) return hit;                                       // show-desktop edge
    if (RightHit(p.x, p.y, barW) != 0) return hit;                               // tray / clock / indicators
    if (!g_btnOver.empty() && p.x >= g_chevRect.left && p.x < g_chevRect.right) return hit;   // overflow chevron
    std::vector<DropBtnGeom> geoms = MainDropGeoms();
    int fallback = geoms.empty() ? g_startRect.right + 8 : geoms.front().rc.left - 1;
    if (fallback < 0) fallback = 0;
    hit.insertPin = DropInsertIndexForX(geoms, p.x, (int)g_pins.size());
    hit.markerX = DropInsertMarkerX(geoms, hit.insertPin, (int)g_pins.size(), fallback);
    for (size_t i = 0; i < g_btns.size(); ++i) {
        const Btn& b = g_btns[i];
        if (b.over || b.rc.right <= b.rc.left) continue;
        if (p.x >= b.rc.left && p.x < b.rc.right) { hit.zone = DZ_BUTTON; hit.btn = (int)i; return hit; }
    }
    hit.zone = DZ_PIN;
    return hit;
}

// Secondary bars live further down main.cpp (SecMon); these are implemented
// there and used by BarDrop and the desktop-icon drag.
static bool SecDropHit(HWND bar, POINT client, DropHit& hit);   // false: not a secondary bar
static void SecDropReveal(HWND bar);                            // un-hide that bar (auto-hide strip)
static bool SecDropHitAtScreen(POINT screen, DropHit& hit, HWND& bar);
static void SecAutoHideTick();
