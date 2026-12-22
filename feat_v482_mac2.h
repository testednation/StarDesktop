#pragma once
// ---- 4.82.0 slice 5: external-restore reverse Genie + --shot render hook ----
// Included right after feat_v481_macos.h. Two independent parts:
//
// A) External restore reverse Genie. 4.81 animates minimize (own + external,
//    via EVENT_SYSTEM_MINIMIZESTART) and StarDesktop-initiated restore
//    (MacRestoreWindow), but a restore StarDesktop did not initiate - taskbar
//    click in another shell, Alt-Tab, the app restoring itself - popped in
//    unanimated, because EVENT_SYSTEM_MINIMIZEEND is delivered after the
//    window is already visible and a reverse overlay then double-images.
//    This slice detects the iconic->restored transition earlier and by more
//    than one route, conceals the just-restored window, runs the existing
//    reverse warp (MacGenieStart, minimizing=false) from the Dock icon using
//    the snapshot 4.81 cached at minimize time, then reveals the real window
//    underneath the overlay's last frames.
//
//    Detection (all filtered to windows with a cached snapshot, <= 8):
//      * EVENT_OBJECT_STATECHANGE (OBJID_WINDOW): earliest signal; the
//        callback re-checks IsIconic itself instead of trusting idChild,
//        whose meaning for state changes is not documented as a state mask.
//      * EVENT_SYSTEM_FOREGROUND: taskbar-click / Alt-Tab restores land here.
//      * EVENT_SYSTEM_MINIMIZESTART / MINIMIZEEND: arm on minimize; the END
//        event is only a late reconcile, never the sole trigger.
//      * Polling reconcile on a hidden window timer (50 ms idle, 16 ms while
//        a window is armed/animating): catches app self-restores that take
//        no foreground and fire no useful event, and re-arms after cooldown.
//        IsIconic on <= 8 HWNDs; the timer early-outs when the cache is empty.
//    A window only triggers if it was first OBSERVED iconic with a fresh
//    snapshot (state machine below), so a stale cache entry for a visible
//    window can never fire, and StarDesktop's own MacRestoreWindow (which
//    consumes the cache entry before activating) cannot double-trigger.
//
//    Concealment, in order, each step verified before the next is tried:
//      1. DWM cloak (DwmSetWindowAttribute DWMWA_CLOAK + DWMWA_CLOAKED
//         verify). Honest expectation: this FAILS for other processes'
//         windows - only the owning process (or the shell, via undocumented
//         COM this code deliberately does not use) can cloak/uncloak, and
//         cross-process calls return E_ACCESSDENIED. It is attempted first
//         because it is the only side-effect-free method if a future
//         Windows (or a StarDesktop-owned window) allows it; failure is
//         normal and falls through immediately, window untouched.
//      2. Layered alpha 0 (add WS_EX_LAYERED if needed, save the original
//         exstyle/alpha/flags/key, SetLayeredWindowAttributes alpha 0,
//         verify alpha reads back 0). This is the house mechanism: WinFx
//         opacity (4.20) and dim-inactive (4.75) already do exactly this to
//         foreign windows and restore it. Skipped when the window already
//         has its own transparency (layered alpha < 255 or a colour key) or
//         WinFx/dim own its alpha. The window stays restored, foregrounded
//         and focused for the whole warp - no DWM minimize/restore
//         animation, no taskbar-button churn, typing still goes to the app.
//      3. Re-minimize (ShowWindow SW_MINIMIZE, with g_macGenieSuppress set so
//         4.81's MINIMIZESTART hook does not snapshot-and-warp it back).
//         Only when the window was foreground at trigger time. The app sees
//         a minimize/restore cycle and Windows' own DWM animations may show
//         at the edges; in exchange a crash mid-animation leaves a plain
//         minimized window the user can click back - the safest failure.
//      4. SW_HIDE, only if registry MacGenieExternalHide=1 (default off):
//         removes the taskbar button, sends WM_SHOWWINDOW, moves focus, and
//         some apps treat hide as minimize-to-tray. Last resort, opt-in.
//    If every method fails (elevated window, UIPI, already-transparent app
//    with the fallbacks gated off) nothing is animated and the restore the
//    user asked for simply stands - the feature never blocks a restore.
//
//    Reveal / never-stranded guarantees:
//      * Cloak/alpha reveal early, at t >= 0.92 of the warp, while the
//        topmost overlay (alpha 255 by then) still covers the window rect,
//        so there is no desktop flash between overlay and real window.
//      * A watchdog on the poll timer force-reveals at
//        start + MacGenieMs + 300 ms (hard cap start + 1500 ms) and finishes
//        a stuck Genie animation; Mac482RestoreHookStop() and
//        WM_ENDSESSION reveal immediately.
//      * As soon as concealment is verified, before the warp starts, a
//        recovery record (hwnd:pid:mode:addedLayer:origAlpha:origFlags:
//        origKey) is written
//        to registry Mac482Concealed, cleared on reveal, and replayed by the
//        next Mac482RestoreHookStart() - the same pattern as 4.75 dim's
//        DimmedWindows - so a force-kill mid-warp is repaired on next launch
//        instead of stranding an invisible window. (A crash still leaves it
//        concealed until StarDesktop next starts; the window is at most
//        ~1.5 s into a warp, but that window of risk is real.)
//      * Focus: wasForeground is recorded at trigger. If the restore did not
//        take foreground (app self-restore), or the user switched away
//        mid-warp, the animation is finished with MacGenieFinish(false) at
//        the early-reveal point so 4.81's finish-time ActivateWindow cannot
//        steal focus. Re-minimize/hide fallbacks are gated to foreground
//        restores for the same reason.
//
//    Skipped, always plain restore: no/stale (>10 min, matching 4.81)
//    snapshot, snapshot cache evicted, reduced motion / MacGenie off /
//    non-mac theme, fullscreen, elevated or integrity-unreadable process,
//    own-process/shell/tool/owned/child windows, already-cloaked windows
//    (another virtual desktop), a Genie animation already running, and bulk
//    restores (Show All): at most one window animates - the foreground one
//    if present, else the first - the rest restore plainly.
//
// B) --shot <scene> <file.png>: deterministic simulated-state screenshots,
//    1280x800, rendered offscreen into a GDI+ bitmap and saved as PNG.
//    Scenes: mac-menu (menu bar + open File menu + Dock), mac-genie (Dock +
//    mid-warp reverse slices at t=0.45), mac-spotlight (pill + results),
//    win95 and xp (era regression). The real paint functions cannot render
//    offscreen without refactor (BarRender/MacSpotPaint read live shell
//    state: g_btns, g_tray, foreground title, g_query/g_results, real
//    icons), so the scene painters here reuse the real layout/geometry
//    (MacMenuRectsFromWidths, MacSpotLayout, MacGenieSliceQuad,
//    MacGenieAlpha, MAC_GENIE_SLICES), the era palette/metrics from
//    feat_v480_themes.h, and the File-menu item list from MacBuildMenu, with
//    fully simulated data: fixed clock, invented app/file names, procedural
//    icons. No real user files, names, or time. Every scene carries a
//    "Simulated scene" caption. Palette/font/DPI globals the painters touch
//    are saved, pinned (light mac palette, Segoe UI, 96 DPI) and restored,
//    so output does not depend on the current theme or call site.
//
// ============================ PARENT INTEGRATION ============================
// 1) Include (after the 4.81 line; this header uses feat_v481_macos.h and
//    feat_v480_themes.h internals, WinFxHasOpacity, DimWinFind, SavePng,
//    ActivateWindow, RegGetDword/RegGetStr/RegSetStr, Sc/FillRectC/
//    FillRectRound/DrawTextC/ToColor and the C_* palette - all defined
//    above that point in main.cpp):
//      #include "feat_v482_mac2.h"   // 4.82.0 external-restore Genie + --shot
//
// 2) --shot, in wWinMain right after cmdLine is read, before --self-test /
//    the watchdog (never touches the shell, like --self-test):
//      int shotRc = 0;
//      if (Mac482ShotTryCommandLine(cmdLine, &shotRc)) return shotRc;
//    Equivalent manual form if you prefer parsing there:
//      return Mac482ShotMain(scene, file);   // 0 ok, 2 unknown scene,
//                                            // 3 save failed, 4 bad args
//    Usage: StarDesktop.exe --shot mac-menu C:\path\mac-menu.png
//    (scene names: mac-menu, mac-genie, mac-spotlight, win95, xp; the file
//    path may be quoted; parent folders are NOT created.)
//
// 3) External-restore hook, UI thread, next to the 4.81 calls:
//      MacGenieInit();  Mac482RestoreHookStart();    // startup
//      Mac482RestoreHookStop();  MacGenieDone();     // shutdown, this order:
//                                                    // reveal before Genie
//                                                    // teardown
//    Start is idempotent and replays any Mac482Concealed recovery record
//    first. No other call sites are required. Optional, recommended:
//    ActivateBtn still calls ActivateWindow for iconic windows; this hook
//    will animate those restores too (cache + armed), but routing them
//    through MacRestoreWindow instead avoids the 1-2 frame flash before
//    concealment and cannot double-trigger (cache is consumed first).
//
// 4) Self-test: call V482Mac2SelfTest() from RunSelfTest next to
//    V481MacSelfTest() (pure logic; no GUI, no registry writes).
//
// Settings (registry, HKCU\Software\StarDesktop; parent adds UI rows if
// wanted): MacGenieExternal DWORD, absent = on in mac themes (same default
// rule as MacGenie; explicit 0 disables external-restore animation only,
// minimize/own-restore Genie unaffected). MacGenieExternalHide DWORD,
// default 0; 1 allows the SW_HIDE last-resort concealment. Duration and
// reduced-motion reuse MacGenieMs / Animations / client-area animation.
//
// Honest limits / risks:
//  * Detection latency: state-change/foreground events usually land within
//    a frame, polling within 16-50 ms, so the restored window can be
//    visible for 1-3 frames before concealment - a brief flash, then the
//    warp. There is no public API that intercepts a restore before the
//    window is shown; this is earlier than MINIMIZEEND, not pre-emptive.
//  * Cloak is expected to be denied cross-process (see above); alpha-0 is
//    the working path. Adding WS_EX_LAYERED to a foreign window can make
//    some DirectX/child-window apps flicker or repaint once on reveal, and
//    a fully transparent layered window lets clicks fall through to the
//    window below for the ~350 ms of the warp (keyboard focus is kept).
//  * Snapshot is from minimize time (<= 10 min old, downscaled to <= 1024px
//    by 4.81): content changed while minimized, or a restore to a different
//    size/maximized state, warps a stale/stretched image. Same limit as
//    4.81's own restore.
//  * One animation at a time (4.81's overlay): a second restore during a
//    warp, and all-but-one of a bulk restore, restore plainly.
//  * Real-Windows behaviour is compile-checked only until smoke-tested:
//    cloak denial, alpha conceal/reveal, re-minimize suppression and the
//    focus rules all need a live check (taskbar click, Alt-Tab, app
//    self-restore, elevated app, Show All).
// ============================================================================

#include <cstdint>
#include <string>

// ---- pure logic (host-testable; no Win32 calls, no GUI) --------------------
// Define MAC482_PURE_ONLY before including to compile only this section plus
// the self-test (the /tmp harness does this natively; main.cpp never does).
typedef unsigned long long Mac482Tick;                 // GetTickCount64 domain

enum Mac482State { MAC482_IDLE = 0, MAC482_ARMED, MAC482_ANIMATING, MAC482_COOLDOWN };
enum Mac482Action { MAC482_ACT_NONE = 0, MAC482_ACT_ARM, MAC482_ACT_TRIGGER, MAC482_ACT_DISARM };
enum Mac482Conceal { MAC482_CONCEAL_NONE = 0, MAC482_CONCEAL_CLOAK, MAC482_CONCEAL_ALPHA,
                     MAC482_CONCEAL_REMINIMIZE, MAC482_CONCEAL_HIDE };
enum Mac482Reveal { MAC482_REVEAL_WAIT = 0, MAC482_REVEAL_EARLY, MAC482_REVEAL_NOW };

// Eligibility blockers, computed by the GUI glue, decided here.
enum {
    MAC482_BLK_NONE = 0, MAC482_BLK_NO_SNAPSHOT = 1, MAC482_BLK_STALE = 2,
    MAC482_BLK_NOT_WANTED = 4, MAC482_BLK_FULLSCREEN = 8, MAC482_BLK_ELEVATED = 16,
    MAC482_BLK_OWN_OR_SHELL = 32, MAC482_BLK_TOOL_OR_OWNED = 64, MAC482_BLK_CLOAKED = 128,
    MAC482_BLK_ANIM_BUSY = 256
};
static bool Mac482Eligible(unsigned blockers) { return blockers == MAC482_BLK_NONE; }

struct Mac482Track {
    uintptr_t id = 0;                                  // HWND as integer
    unsigned pid = 0;                                  // HWND-reuse guard
    int state = MAC482_IDLE;
    Mac482Tick cooldownUntil = 0;
    Mac482Tick lastTrigger = 0;
};
static const Mac482Tick MAC482_COOLDOWN_MS = 1200;     // > warp + reveal + focus settle
static const Mac482Tick MAC482_SNAPSHOT_MAX_AGE_MS = 10 * 60 * 1000;   // matches 4.81

// One reconcile step. iconic/hasSnapshot/blockers are the current observation;
// blockers must already include NO_SNAPSHOT/STALE/NOT_WANTED/ANIM_BUSY etc.
// Returns the action; the track state is updated in place. Triggering moves
// to ANIMATING; the GUI calls Mac482AnimFinished() when the warp ends.
static int Mac482Step(Mac482Track& t, bool iconic, unsigned blockers, Mac482Tick now) {
    switch (t.state) {
    case MAC482_ANIMATING:
        return MAC482_ACT_NONE;                        // incl. our own re-minimize/restore cycle
    case MAC482_COOLDOWN:
        if (now < t.cooldownUntil) return MAC482_ACT_NONE;
        t.state = MAC482_IDLE;                         // fall through and re-evaluate now
        [[fallthrough]];
    case MAC482_IDLE:
        if (iconic && !(blockers & (MAC482_BLK_NO_SNAPSHOT | MAC482_BLK_STALE))) {
            t.state = MAC482_ARMED;
            return MAC482_ACT_ARM;
        }
        return MAC482_ACT_NONE;
    case MAC482_ARMED:
        if (iconic) {
            if (blockers & (MAC482_BLK_NO_SNAPSHOT | MAC482_BLK_STALE)) {
                t.state = MAC482_IDLE;                 // cache evicted/expired while minimized
                return MAC482_ACT_DISARM;
            }
            return MAC482_ACT_NONE;
        }
        // iconic -> restored transition observed.
        if (!Mac482Eligible(blockers)) {               // plain restore stands; never queue
            t.state = MAC482_IDLE;
            return MAC482_ACT_DISARM;
        }
        t.state = MAC482_ANIMATING;
        t.lastTrigger = now;
        return MAC482_ACT_TRIGGER;
    }
    return MAC482_ACT_NONE;
}
static void Mac482AnimFinished(Mac482Track& t, Mac482Tick now) {
    t.state = MAC482_COOLDOWN;
    t.cooldownUntil = now + MAC482_COOLDOWN_MS;
}
// HWND reuse: a track only applies to the process it was armed for.
static bool Mac482SameWindow(const Mac482Track& t, unsigned observedPid) {
    return t.pid != 0 && t.pid == observedPid;
}
// Bulk restore: animate the foreground candidate if there is one, else the
// first; -1 when there are no candidates. Caller disarms the rest.
static int Mac482PickBatch(const bool* isForeground, int count) {
    if (!isForeground || count <= 0) return -1;
    for (int i = 0; i < count; ++i) if (isForeground[i]) return i;
    return 0;
}
// Concealment chain order. Re-minimize/hide move focus, so they require a
// foreground restore; hide additionally requires the opt-in setting.
static int Mac482PickConceal(bool cloakOk, bool alphaOk, bool reminimizeOk, bool hideOk,
                             bool wasForeground, bool hideAllowed) {
    if (cloakOk) return MAC482_CONCEAL_CLOAK;
    if (alphaOk) return MAC482_CONCEAL_ALPHA;
    if (wasForeground && reminimizeOk) return MAC482_CONCEAL_REMINIMIZE;
    if (wasForeground && hideAllowed && hideOk) return MAC482_CONCEAL_HIDE;
    return MAC482_CONCEAL_NONE;
}
// Reveal timing. Early reveal (under the overlay) only for cloak/alpha;
// deadline is animMs + grace, hard-capped, and always wins.
static Mac482Tick Mac482DeadlineMs(int animMs) {
    if (animMs < 120) animMs = 120;
    if (animMs > 900) animMs = 900;
    Mac482Tick d = (Mac482Tick)animMs + 300;
    return d > 1500 ? 1500 : d;
}
static int Mac482RevealDue(int mode, Mac482Tick start, int animMs, Mac482Tick now, bool animActive) {
    if (mode == MAC482_CONCEAL_NONE) return MAC482_REVEAL_NOW;
    Mac482Tick elapsed = now >= start ? now - start : 0;
    if (!animActive) return MAC482_REVEAL_NOW;         // warp ended (or never started)
    if (elapsed >= Mac482DeadlineMs(animMs)) return MAC482_REVEAL_NOW;
    if ((mode == MAC482_CONCEAL_CLOAK || mode == MAC482_CONCEAL_ALPHA) &&
        animMs > 0 && elapsed * 100 >= (Mac482Tick)animMs * 92)
        return MAC482_REVEAL_EARLY;
    return MAC482_REVEAL_WAIT;
}
// Recovery record: "hwndHex:pid:mode:addedLayer:origAlpha:origFlags:origKey".
struct Mac482Record {
    uintptr_t id = 0; unsigned pid = 0; int mode = MAC482_CONCEAL_NONE;
    bool addedLayer = false; unsigned origAlpha = 255; unsigned origFlags = 0; unsigned origKey = 0;
};
static std::wstring Mac482RecordSerialize(const Mac482Record& r) {
    if (!r.id || r.mode == MAC482_CONCEAL_NONE || r.mode == MAC482_CONCEAL_REMINIMIZE) return L"";
    wchar_t buf[128];
    // Manual hex/decimal formatting: identical output on MSVC/MinGW/host.
    auto hex = [](wchar_t* dst, unsigned long long v) {
        wchar_t tmp[20]; int n = 0;
        if (!v) tmp[n++] = L'0';
        while (v) { int d = (int)(v & 0xF); tmp[n++] = (wchar_t)(d < 10 ? L'0' + d : L'a' + d - 10); v >>= 4; }
        int i = 0; while (n) dst[i++] = tmp[--n]; dst[i] = 0;
    };
    auto dec = [](wchar_t* dst, unsigned long long v) {
        wchar_t tmp[24]; int n = 0;
        if (!v) tmp[n++] = L'0';
        while (v) { tmp[n++] = (wchar_t)(L'0' + (v % 10)); v /= 10; }
        int i = 0; while (n) dst[i++] = tmp[--n]; dst[i] = 0;
    };
    wchar_t a[24], b[24], c[24], d[24], e[24], f[24], g[24];
    hex(a, (unsigned long long)r.id); dec(b, r.pid); dec(c, (unsigned long long)r.mode);
    dec(d, r.addedLayer ? 1 : 0); dec(e, r.origAlpha); dec(f, r.origFlags); dec(g, r.origKey);
    int pos = 0;
    const wchar_t* parts[7] = { a, b, c, d, e, f, g };
    for (int i = 0; i < 7; ++i) {
        if (i) buf[pos++] = L':';
        for (const wchar_t* p = parts[i]; *p; ++p) buf[pos++] = *p;
    }
    buf[pos] = 0;
    return std::wstring(buf);
}
static bool Mac482RecordParse(const std::wstring& s, Mac482Record& r) {
    unsigned long long v[7] = {};
    size_t pos = 0;
    for (int i = 0; i < 7; ++i) {
        if (pos >= s.size()) return false;
        bool any = false;
        unsigned long long n = 0;
        while (pos < s.size() && s[pos] != L':') {
            wchar_t ch = s[pos++];
            int digit;
            if (i == 0) {                              // hwnd is hex
                if (ch >= L'0' && ch <= L'9') digit = ch - L'0';
                else if (ch >= L'a' && ch <= L'f') digit = ch - L'a' + 10;
                else if (ch >= L'A' && ch <= L'F') digit = ch - L'A' + 10;
                else return false;
                n = n * 16 + (unsigned)digit;
            } else {
                if (ch < L'0' || ch > L'9') return false;
                n = n * 10 + (unsigned)(ch - L'0');
            }
            any = true;
        }
        if (!any) return false;
        v[i] = n;
        if (i < 6) { if (pos >= s.size() || s[pos] != L':') return false; ++pos; }
    }
    if (pos != s.size() || !v[0]) return false;
    r.id = (uintptr_t)v[0]; r.pid = (unsigned)v[1]; r.mode = (int)v[2];
    r.addedLayer = v[3] != 0; r.origAlpha = (unsigned)v[4];
    r.origFlags = (unsigned)v[5]; r.origKey = (unsigned)v[6];
    return r.mode == MAC482_CONCEAL_CLOAK || r.mode == MAC482_CONCEAL_ALPHA ||
           r.mode == MAC482_CONCEAL_HIDE;
}
// --shot scenes + argv shape (pure; the painters are in the GUI section).
enum { MAC482_SCENE_MAC_MENU = 0, MAC482_SCENE_MAC_GENIE, MAC482_SCENE_MAC_SPOTLIGHT,
       MAC482_SCENE_WIN95, MAC482_SCENE_XP, MAC482_SCENE_COUNT };
static const int MAC482_SHOT_W = 1280, MAC482_SHOT_H = 800;
static bool Mac482StrEqNoCase(const wchar_t* a, const wchar_t* b) {
    if (!a || !b) return false;
    for (;; ++a, ++b) {
        wchar_t x = *a, y = *b;
        if (x >= L'A' && x <= L'Z') x = (wchar_t)(x - L'A' + L'a');
        if (y >= L'A' && y <= L'Z') y = (wchar_t)(y - L'A' + L'a');
        if (x != y) return false;
        if (!x) return true;
    }
}
static int Mac482SceneId(const wchar_t* scene) {
    if (Mac482StrEqNoCase(scene, L"mac-menu")) return MAC482_SCENE_MAC_MENU;
    if (Mac482StrEqNoCase(scene, L"mac-genie")) return MAC482_SCENE_MAC_GENIE;
    if (Mac482StrEqNoCase(scene, L"mac-spotlight")) return MAC482_SCENE_MAC_SPOTLIGHT;
    if (Mac482StrEqNoCase(scene, L"win95")) return MAC482_SCENE_WIN95;
    if (Mac482StrEqNoCase(scene, L"xp")) return MAC482_SCENE_XP;
    return -1;
}
// Finds "--shot <scene> <file>" anywhere in argv; returns false when absent.
// sceneIdx/fileIdx are set only on success; a dangling --shot sets
// *malformed (when given) so the caller can fail instead of starting the shell.
static bool Mac482ShotParseArgv(int argc, const wchar_t* const* argv,
                               int* sceneIdx, int* fileIdx, bool* malformed) {
    if (malformed) *malformed = false;
    if (!argv || argc < 1) return false;
    for (int i = 1; i < argc; ++i) {
        if (!Mac482StrEqNoCase(argv[i], L"--shot")) continue;
        if (i + 2 >= argc || !argv[i + 1] || !argv[i + 1][0] || !argv[i + 2] || !argv[i + 2][0]) {
            if (malformed) *malformed = true;
            return false;
        }
        if (sceneIdx) *sceneIdx = i + 1;
        if (fileIdx) *fileIdx = i + 2;
        return true;
    }
    return false;
}

// ---- self-test (pure logic; no GUI, no registry writes) --------------------
static void STAdd(const std::wstring& s);              // defined in main.cpp (~37840)
static void STCheck(bool ok, const std::wstring& what, const std::wstring& detail);
static void V482Mac2SelfTest() {
    STAdd(L"");
    STAdd(L"4.82.0 external-restore Genie + --shot scenes");
    {   // arm -> trigger -> cooldown -> re-arm, the happy path
        Mac482Track t; t.id = 0x1234; t.pid = 42;
        bool ok = Mac482Step(t, true, MAC482_BLK_NONE, 1000) == MAC482_ACT_ARM && t.state == MAC482_ARMED;
        ok = ok && Mac482Step(t, true, MAC482_BLK_NONE, 1100) == MAC482_ACT_NONE && t.state == MAC482_ARMED;
        ok = ok && Mac482Step(t, false, MAC482_BLK_NONE, 1200) == MAC482_ACT_TRIGGER && t.state == MAC482_ANIMATING;
        ok = ok && Mac482Step(t, true, MAC482_BLK_NONE, 1250) == MAC482_ACT_NONE;   // our re-minimize: no re-trigger
        ok = ok && Mac482Step(t, false, MAC482_BLK_NONE, 1300) == MAC482_ACT_NONE;  // our final restore: ditto
        Mac482AnimFinished(t, 1550);
        ok = ok && t.state == MAC482_COOLDOWN;
        ok = ok && Mac482Step(t, true, MAC482_BLK_NONE, 1600) == MAC482_ACT_NONE && t.state == MAC482_COOLDOWN;
        ok = ok && Mac482Step(t, true, MAC482_BLK_NONE, 1550 + MAC482_COOLDOWN_MS) == MAC482_ACT_ARM;
        STCheck(ok, L"external-restore state machine: arm/trigger/cooldown/re-arm", L"");
    }
    {   // never observed iconic = never triggers, however fresh the snapshot
        Mac482Track t; t.pid = 7;
        bool ok = Mac482Step(t, false, MAC482_BLK_NONE, 0) == MAC482_ACT_NONE && t.state == MAC482_IDLE;
        // no snapshot while iconic: stay idle, arm when the cache entry lands
        ok = ok && Mac482Step(t, true, MAC482_BLK_NO_SNAPSHOT, 10) == MAC482_ACT_NONE && t.state == MAC482_IDLE;
        ok = ok && Mac482Step(t, true, MAC482_BLK_NONE, 20) == MAC482_ACT_ARM;
        // snapshot expires/evicted while minimized: disarm, restore is plain
        ok = ok && Mac482Step(t, true, MAC482_BLK_STALE, 30) == MAC482_ACT_DISARM && t.state == MAC482_IDLE;
        ok = ok && Mac482Step(t, false, MAC482_BLK_NONE, 40) == MAC482_ACT_NONE;
        STCheck(ok, L"no arm without observed iconic + fresh snapshot; stale cache disarms", L"");
    }
    {   // every blocker individually vetoes the trigger and disarms
        const unsigned blks[] = { MAC482_BLK_NOT_WANTED, MAC482_BLK_FULLSCREEN, MAC482_BLK_ELEVATED,
                                  MAC482_BLK_OWN_OR_SHELL, MAC482_BLK_TOOL_OR_OWNED, MAC482_BLK_CLOAKED,
                                  MAC482_BLK_ANIM_BUSY, MAC482_BLK_NO_SNAPSHOT, MAC482_BLK_STALE };
        bool ok = true;
        for (unsigned b : blks) {
            Mac482Track t; t.pid = 9;
            Mac482Step(t, true, MAC482_BLK_NONE, 0);
            if (Mac482Step(t, false, b, 100) != MAC482_ACT_DISARM || t.state != MAC482_IDLE) ok = false;
            if (Mac482Eligible(b)) ok = false;
        }
        STCheck(ok && Mac482Eligible(MAC482_BLK_NONE),
                L"each eligibility blocker vetoes external-restore animation", L"");
    }
    {
        bool fg1[] = { false, false, true, false };
        bool fg2[] = { false, false };
        bool ok = Mac482PickBatch(fg1, 4) == 2 && Mac482PickBatch(fg2, 2) == 0 &&
                  Mac482PickBatch(fg2, 0) == -1 && Mac482PickBatch(nullptr, 3) == -1;
        Mac482Track t; t.pid = 100;
        ok = ok && Mac482SameWindow(t, 100) && !Mac482SameWindow(t, 101);
        STCheck(ok, L"bulk restore picks foreground candidate; HWND-reuse pid guard", L"");
    }
    {
        bool ok = Mac482PickConceal(true, true, true, true, true, true) == MAC482_CONCEAL_CLOAK;
        ok = ok && Mac482PickConceal(false, true, true, true, false, false) == MAC482_CONCEAL_ALPHA;
        ok = ok && Mac482PickConceal(false, false, true, true, true, false) == MAC482_CONCEAL_REMINIMIZE;
        ok = ok && Mac482PickConceal(false, false, false, true, true, true) == MAC482_CONCEAL_HIDE;
        ok = ok && Mac482PickConceal(false, false, true, true, false, true) == MAC482_CONCEAL_NONE;  // focus gate
        ok = ok && Mac482PickConceal(false, false, false, true, true, false) == MAC482_CONCEAL_NONE; // hide opt-in
        STCheck(ok, L"concealment chain order + foreground/opt-in gates", L"");
    }
    {
        bool ok = Mac482DeadlineMs(350) == 650 && Mac482DeadlineMs(900) == 1200 &&
                  Mac482DeadlineMs(5000) == 1200 && Mac482DeadlineMs(10) == 420;
        ok = ok && Mac482RevealDue(MAC482_CONCEAL_ALPHA, 1000, 350, 1000 + 321, true) == MAC482_REVEAL_WAIT;
        ok = ok && Mac482RevealDue(MAC482_CONCEAL_ALPHA, 1000, 350, 1000 + 322, true) == MAC482_REVEAL_EARLY;
        ok = ok && Mac482RevealDue(MAC482_CONCEAL_CLOAK, 1000, 350, 1000 + 322, true) == MAC482_REVEAL_EARLY;
        ok = ok && Mac482RevealDue(MAC482_CONCEAL_REMINIMIZE, 1000, 350, 1000 + 322, true) == MAC482_REVEAL_WAIT;
        ok = ok && Mac482RevealDue(MAC482_CONCEAL_HIDE, 1000, 350, 1000 + 649, true) == MAC482_REVEAL_WAIT;
        ok = ok && Mac482RevealDue(MAC482_CONCEAL_HIDE, 1000, 350, 1000 + 650, true) == MAC482_REVEAL_NOW;
        ok = ok && Mac482RevealDue(MAC482_CONCEAL_ALPHA, 1000, 350, 1100, false) == MAC482_REVEAL_NOW;
        STCheck(ok, L"reveal timing: early at 92% (cloak/alpha), hard deadline always wins", L"");
    }
    {
        Mac482Record r; r.id = (uintptr_t)0xABCDEF; r.pid = 4242; r.mode = MAC482_CONCEAL_ALPHA;
        r.addedLayer = true; r.origAlpha = 255; r.origFlags = 2; r.origKey = 0x112233;
        Mac482Record q;
        bool ok = Mac482RecordParse(Mac482RecordSerialize(r), q) && q.id == r.id && q.pid == r.pid &&
                  q.mode == r.mode && q.addedLayer && q.origAlpha == 255 && q.origFlags == 2 &&
                  q.origKey == 0x112233;
        Mac482Record none; none.id = 0x1234; none.mode = MAC482_CONCEAL_REMINIMIZE;
        ok = ok && Mac482RecordSerialize(none).empty();
        ok = ok && !Mac482RecordParse(L"garbage", q) && !Mac482RecordParse(L"0:1:2:0:255:0:0", q) &&
             !Mac482RecordParse(L"1234:1:99:0:255:0:0", q);
        STCheck(ok, L"concealment recovery record round-trips; malformed records rejected", L"");
    }
    {
        bool ok = Mac482SceneId(L"mac-menu") == MAC482_SCENE_MAC_MENU &&
                  Mac482SceneId(L"MAC-GENIE") == MAC482_SCENE_MAC_GENIE &&
                  Mac482SceneId(L"mac-spotlight") == MAC482_SCENE_MAC_SPOTLIGHT &&
                  Mac482SceneId(L"win95") == MAC482_SCENE_WIN95 &&
                  Mac482SceneId(L"xp") == MAC482_SCENE_XP &&
                  Mac482SceneId(L"vista") == -1 && Mac482SceneId(nullptr) == -1 && Mac482SceneId(L"") == -1;
        const wchar_t* argv[] = { L"StarDesktop.exe", L"--shot", L"mac-menu", L"out.png" };
        int si = -1, fi = -1; bool malformed = true;
        ok = ok && Mac482ShotParseArgv(4, argv, &si, &fi, &malformed) && si == 2 && fi == 3 && !malformed;
        const wchar_t* argv2[] = { L"StarDesktop.exe", L"--child" };
        ok = ok && !Mac482ShotParseArgv(2, argv2, &si, &fi, &malformed) && !malformed;
        const wchar_t* argv3[] = { L"StarDesktop.exe", L"--shot", L"mac-menu" };
        ok = ok && !Mac482ShotParseArgv(3, argv3, &si, &fi, &malformed) && malformed;
        ok = ok && MAC482_SHOT_W == 1280 && MAC482_SHOT_H == 800 && MAC482_SCENE_COUNT == 5;
        STCheck(ok, L"--shot scene names + argv shape (incl. malformed detection)", L"");
    }
}

#ifndef MAC482_PURE_ONLY
// ---- GUI glue: external-restore hook ---------------------------------------
#include <map>
#include <vector>
#ifndef DWMWA_CLOAK
#define DWMWA_CLOAK 13
#endif
#ifndef DWMWA_CLOAKED
#define DWMWA_CLOAKED 14
#endif
#ifndef DWM_CLOAKED_APP
#define DWM_CLOAKED_APP 0x00000001
#endif

static bool Mac482ExternalWanted() {
    // Registry + SPI reads, cached 250 ms: the poll reconcile asks per window.
    static Mac482Tick s_at = 0;
    static bool s_val = false;
    Mac482Tick now = GetTickCount64();
    if (now - s_at < 250 && s_at != 0) return s_val;
    s_at = now;
    s_val = MacGenieWanted() &&
            MacSettingDefaultOn(MacThemeActive(), RegGetDword(L"MacGenieExternal", 2));
    return s_val;
}
static bool Mac482HideAllowed() { return RegGetDword(L"MacGenieExternalHide", 0) != 0; }

struct Mac482ConcealState {
    HWND w = nullptr; DWORD pid = 0; int mode = MAC482_CONCEAL_NONE;
    bool addedLayer = false; BYTE origAlpha = 255; DWORD origFlags = 0; COLORREF origKey = 0;
    Mac482Tick start = 0; int animMs = 350; bool wasForeground = false; bool revealed = false;
};
static Mac482ConcealState g_mac482Conceal;
static std::map<HWND, Mac482Track> g_mac482Tracks;
static HWND g_mac482Wnd = nullptr;                     // hidden timer/broadcast window
static HWINEVENTHOOK g_mac482Hooks[4] = {};
static int g_mac482TimerMs = 0;
static const wchar_t* CLS_MAC482 = L"StarDesktopMac482";
static const UINT MAC482_TIMER_ID = 482;

static void Mac482PersistRecord() {
    Mac482Record r;
    r.id = (uintptr_t)g_mac482Conceal.w; r.pid = g_mac482Conceal.pid;
    r.mode = g_mac482Conceal.mode; r.addedLayer = g_mac482Conceal.addedLayer;
    r.origAlpha = g_mac482Conceal.origAlpha; r.origFlags = g_mac482Conceal.origFlags;
    r.origKey = g_mac482Conceal.origKey;
    RegSetStr(L"Mac482Concealed", Mac482RecordSerialize(r));
}
static void Mac482ClearRecord() { RegSetStr(L"Mac482Concealed", L""); }

// Reveal one concealed window described by (w, mode, addedLayer, orig*).
// Best-effort and idempotent; safe on a dead HWND. Focus is the caller's job.
static void Mac482RevealWindow(HWND w, int mode, bool addedLayer,
                               BYTE origAlpha, DWORD origFlags, COLORREF origKey) {
    if (!w || !IsWindow(w)) return;
    switch (mode) {
    case MAC482_CONCEAL_CLOAK: {
        BOOL off = FALSE;
        DwmSetWindowAttribute(w, DWMWA_CLOAK, &off, sizeof(off));
        break; }
    case MAC482_CONCEAL_ALPHA: {
        if (origFlags) SetLayeredWindowAttributes(w, origKey, origAlpha, origFlags);
        else SetLayeredWindowAttributes(w, 0, 255, LWA_ALPHA);
        if (addedLayer) {
            LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
            if (ex & WS_EX_LAYERED) SetWindowLongPtrW(w, GWL_EXSTYLE, ex & ~WS_EX_LAYERED);
        }
        break; }
    case MAC482_CONCEAL_HIDE:
        ShowWindow(w, SW_SHOWNOACTIVATE);
        break;
    case MAC482_CONCEAL_REMINIMIZE:
        if (IsIconic(w)) ShowWindow(w, SW_SHOWNOACTIVATE);
        break;
    default: break;
    }
}
static void Mac482RevealNow(bool activateIfForeground) {
    Mac482ConcealState& c = g_mac482Conceal;
    if (!c.w || c.mode == MAC482_CONCEAL_NONE) return;
    HWND w = c.w;
    bool wasFg = c.wasForeground;
    if (!c.revealed) {
        Mac482RevealWindow(w, c.mode, c.addedLayer, c.origAlpha, c.origFlags, c.origKey);
        c.revealed = true;
    }
    Mac482ClearRecord();
    c.w = nullptr; c.mode = MAC482_CONCEAL_NONE;
    if (activateIfForeground && wasFg && IsWindow(w) && !IsIconic(w)) ActivateWindow(w);
}
// Crash/force-kill repair, replayed at hook start (dim's DimmedWindows pattern).
static void Mac482RestorePersisted() {
    std::wstring text = RegGetStr(L"Mac482Concealed");
    if (text.empty()) return;
    Mac482ClearRecord();
    Mac482Record r;
    if (!Mac482RecordParse(text, r)) return;
    HWND w = (HWND)r.id;
    if (!IsWindow(w)) return;
    DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
    if (pid != r.pid) return;                          // HWND reused by another process
    Mac482RevealWindow(w, r.mode, r.addedLayer, (BYTE)r.origAlpha, r.origFlags, (COLORREF)r.origKey);
}

// Elevated / integrity-unreadable => skip (concealment would be UIPI-denied
// anyway; do not touch the window at all).
static DWORD Mac482OwnIntegrityRid() {
    static DWORD rid = 0;
    if (rid) return rid;
    HANDLE tok = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        BYTE buf[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE] = {};
        DWORD need = 0;
        if (GetTokenInformation(tok, TokenIntegrityLevel, buf, sizeof(buf), &need)) {
            TOKEN_MANDATORY_LABEL* label = (TOKEN_MANDATORY_LABEL*)buf;
            DWORD count = *GetSidSubAuthorityCount(label->Label.Sid);
            if (count) rid = *GetSidSubAuthority(label->Label.Sid, count - 1);
        }
        CloseHandle(tok);
    }
    if (!rid) rid = 0x2000;                            // medium, the usual shell level
    return rid;
}
static bool Mac482ElevatedOrUnknown(HWND w) {
    DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
    if (!pid) return true;
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return true;
    HANDLE tok = nullptr;
    bool unknown = true;
    if (OpenProcessToken(proc, TOKEN_QUERY, &tok)) {
        BYTE buf[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE] = {};
        DWORD need = 0;
        if (GetTokenInformation(tok, TokenIntegrityLevel, buf, sizeof(buf), &need)) {
            TOKEN_MANDATORY_LABEL* label = (TOKEN_MANDATORY_LABEL*)buf;
            DWORD count = *GetSidSubAuthorityCount(label->Label.Sid);
            if (count) unknown = *GetSidSubAuthority(label->Label.Sid, count - 1) > Mac482OwnIntegrityRid();
        }
        CloseHandle(tok);
    }
    CloseHandle(proc);
    return unknown;
}
static bool Mac482ShellClass(HWND w) {
    wchar_t cls[64] = {};
    if (!GetClassNameW(w, cls, 64)) return true;
    static const wchar_t* shell[] = { L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"Progman",
                                      L"WorkerW", L"DV2ControlHost", L"MsgrIMEWindowClass",
                                      L"StarDesktopMacGenie", L"StarDesktopMacSpotlight",
                                      L"StarDesktopDock", L"StarDesktopMac482" };
    for (const wchar_t* s : shell) if (Mac482StrEqNoCase(cls, s)) return true;
    return false;
}
// Blockers for a candidate right now. The cheap set (snapshot/theme/busy)
// is all arming needs; the full set (class/style/cloak/fullscreen/integrity)
// is only computed at the trigger decision, not on every poll tick.
static unsigned Mac482Blockers(HWND w, Mac482Tick now, bool full) {
    unsigned b = MAC482_BLK_NONE;
    auto it = g_macSnapCache.find(w);
    if (it == g_macSnapCache.end() || !it->second.bmp) b |= MAC482_BLK_NO_SNAPSHOT;
    else if (now - it->second.tick > MAC482_SNAPSHOT_MAX_AGE_MS) b |= MAC482_BLK_STALE;
    if (!Mac482ExternalWanted()) b |= MAC482_BLK_NOT_WANTED;
    if (g_macGenie.active || g_mac482Conceal.w) b |= MAC482_BLK_ANIM_BUSY;
    if (!full) return b;
    DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
    if (!pid || pid == GetCurrentProcessId() || w == g_taskbar || w == g_desktop ||
        Mac482ShellClass(w))
        b |= MAC482_BLK_OWN_OR_SHELL;
    LONG_PTR style = GetWindowLongPtrW(w, GWL_STYLE);
    LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
    if ((style & WS_CHILD) || (ex & WS_EX_TOOLWINDOW) || GetWindow(w, GW_OWNER))
        b |= MAC482_BLK_TOOL_OR_OWNED;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
        b |= MAC482_BLK_CLOAKED;
    RECT wr = {};
    if (GetWindowRect(w, &wr) && MacIsFullscreen(w, wr)) b |= MAC482_BLK_FULLSCREEN;
    if (!(b & MAC482_BLK_OWN_OR_SHELL) && Mac482ElevatedOrUnknown(w)) b |= MAC482_BLK_ELEVATED;
    return b;
}
static bool Mac482AlphaConcealable(HWND w, bool* addedLayer, BYTE* origAlpha,
                                   DWORD* origFlags, COLORREF* origKey) {
    if (WinFxHasOpacity(w)) return false;              // WinFx/rules own its alpha
    DimWinState* dim = DimWinFind(w);
    if (dim && (dim->dimmed || dim->addedLayer)) return false;   // dim owns its alpha
    LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
    *addedLayer = !(ex & WS_EX_LAYERED);
    *origAlpha = 255; *origFlags = 0; *origKey = 0;
    if (!*addedLayer) {
        COLORREF key = 0; BYTE alpha = 255; DWORD flags = 0;
        if (!GetLayeredWindowAttributes(w, &key, &alpha, &flags)) return false;  // ULW per-pixel etc.
        if ((flags & LWA_COLORKEY) || ((flags & LWA_ALPHA) && alpha < 255)) return false;
        *origAlpha = alpha; *origFlags = flags; *origKey = key;
    }
    return true;
}
// Try the concealment chain. On success g_mac482Conceal describes the window
// and the recovery record is already persisted. On failure the window is
// exactly as the restore left it.
static bool Mac482Conceal(HWND w, bool wasForeground) {
    Mac482ConcealState c;
    c.w = w; GetWindowThreadProcessId(w, &c.pid);
    c.start = GetTickCount64(); c.animMs = MacGenieMs();
    c.wasForeground = wasForeground; c.revealed = false;
    // 1) Cloak: expected E_ACCESSDENIED cross-process; verified, never assumed.
    {
        BOOL on = TRUE;
        if (SUCCEEDED(DwmSetWindowAttribute(w, DWMWA_CLOAK, &on, sizeof(on)))) {
            DWORD cloaked = 0;
            if (SUCCEEDED(DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
                (cloaked & DWM_CLOAKED_APP)) {
                c.mode = MAC482_CONCEAL_CLOAK;
                g_mac482Conceal = c; Mac482PersistRecord();
                return true;
            }
            BOOL off = FALSE;                          // set claimed success but did not cloak: undo
            DwmSetWindowAttribute(w, DWMWA_CLOAK, &off, sizeof(off));
        }
    }
    // 2) Layered alpha 0 (WinFx/dim house mechanism), verified by read-back.
    {
        bool added = false; BYTE oa = 255; DWORD of = 0; COLORREF ok = 0;
        if (Mac482AlphaConcealable(w, &added, &oa, &of, &ok)) {
            bool applied = true;
            if (added) {
                LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
                SetLastError(0);
                LONG_PTR prev = SetWindowLongPtrW(w, GWL_EXSTYLE, ex | WS_EX_LAYERED);
                applied = prev != 0 || GetLastError() == 0;
                applied = applied && (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_LAYERED) != 0;
            }
            if (applied) applied = SetLayeredWindowAttributes(w, 0, 0, LWA_ALPHA) != FALSE;
            BYTE alpha = 255; DWORD flags = 0; COLORREF key = 0;
            if (applied) applied = GetLayeredWindowAttributes(w, &key, &alpha, &flags) &&
                                   (flags & LWA_ALPHA) && alpha == 0;
            if (applied) {
                c.mode = MAC482_CONCEAL_ALPHA; c.addedLayer = added;
                c.origAlpha = oa; c.origFlags = of; c.origKey = ok;
                g_mac482Conceal = c; Mac482PersistRecord();
                return true;
            }
            Mac482RevealWindow(w, MAC482_CONCEAL_ALPHA, added, oa, of, ok);   // roll back partial apply
        }
    }
    // 3) Re-minimize (foreground restores only; crash-safe, app sees a cycle).
    if (wasForeground) {
        g_macGenieSuppress = w;                        // 4.81 hook must not warp this minimize
        g_macGenieSuppressAt = GetTickCount64();
        ShowWindow(w, SW_MINIMIZE);
        if (IsIconic(w)) {
            c.mode = MAC482_CONCEAL_REMINIMIZE;
            g_mac482Conceal = c;                       // no record: minimized is a safe state
            return true;
        }
    }
    // 4) SW_HIDE, opt-in only.
    if (wasForeground && Mac482HideAllowed()) {
        ShowWindow(w, SW_HIDE);
        if (!IsWindowVisible(w)) {
            c.mode = MAC482_CONCEAL_HIDE;
            g_mac482Conceal = c; Mac482PersistRecord();
            return true;
        }
        ShowWindow(w, SW_SHOWNOACTIVATE);              // hide did not take: put it back
    }
    return false;
}
// Trigger path: conceal, then run 4.81's reverse warp from the Dock icon.
static bool Mac482BeginExternalRestore(HWND w) {
    auto it = g_macSnapCache.find(w);
    if (it == g_macSnapCache.end() || !it->second.bmp) return false;
    if (GetTickCount64() - it->second.tick > MAC482_SNAPSHOT_MAX_AGE_MS) return false;
    HWND fg = GetForegroundWindow();
    bool wasForeground = fg && (fg == w || GetAncestor(fg, GA_ROOT) == w);
    RECT src = it->second.rect;
    RECT cur = {};
    if (GetWindowRect(w, &cur) && cur.right - cur.left >= 80 && cur.bottom - cur.top >= 60 &&
        !IsIconic(w))
        src = cur;                                     // restored size/pos wins over minimize-time rect
    // 4.82.1: extract & erase snapshot BEFORE Mac482Conceal (ShowWindow pumps messages and could invalidate `it`)
    MacSnapCache snap = it->second;
    g_macSnapCache.erase(it);                          // consumed, like MacRestoreWindow
    if (!Mac482Conceal(w, wasForeground)) {            // plain restore stands
        if (g_macSnapCache.find(w) == g_macSnapCache.end()) g_macSnapCache[w] = snap;
        else if (snap.bmp) DeleteObject(snap.bmp);
        return false;
    }
    RECT dst = MacGenieTargetRect(w, src);
    if (!MacGenieStart(w, false, snap.bmp, snap.w, snap.h, src, dst)) {
        Mac482RevealNow(true);                         // warp refused: reveal + focus at once
        return false;
    }
    g_mac482Conceal.start = GetTickCount64();          // deadline runs from warp start
    g_mac482Conceal.animMs = MacGenieMs();
    return true;
}
static Mac482Track* Mac482TrackFor(HWND w) {
    DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
    auto it = g_mac482Tracks.find(w);
    if (it != g_mac482Tracks.end() && Mac482SameWindow(it->second, pid)) return &it->second;
    Mac482Track t; t.id = (uintptr_t)w; t.pid = pid;
    g_mac482Tracks[w] = t;
    return &g_mac482Tracks[w];
}
// Reconcile one window. allowTrigger=false during the bulk-pick pass.
static int Mac482Observe(HWND w, bool allowTrigger) {
    if (!w || !IsWindow(w)) return MAC482_ACT_NONE;
    if (g_mac482Conceal.w == w) return MAC482_ACT_NONE;
    Mac482Track* t = Mac482TrackFor(w);
    Mac482Tick now = GetTickCount64();
    bool triggerDecision = t->state == MAC482_ARMED && !IsIconic(w);
    unsigned blockers = Mac482Blockers(w, now, triggerDecision);
    if (!allowTrigger && t->state == MAC482_ARMED && !IsIconic(w))
        blockers |= MAC482_BLK_ANIM_BUSY;              // bulk pass decides first
    int act = Mac482Step(*t, IsIconic(w) != FALSE, blockers, now);
    if (act == MAC482_ACT_TRIGGER) {
        if (!Mac482BeginExternalRestore(w)) Mac482AnimFinished(*t, GetTickCount64());
    }
    return act;
}
// Watchdog + poll reconcile. Also the never-stranded guarantee.
static void Mac482PollTick() {
    Mac482Tick now = GetTickCount64();
    // Concealment watchdog first: reveal timing beats everything else.
    if (g_mac482Conceal.w) {
        Mac482ConcealState& c = g_mac482Conceal;
        HWND w = c.w;
        bool wasFg = c.wasForeground;
        bool animActive = g_macGenie.active && g_macGenie.target == w;
        int due = Mac482RevealDue(c.mode, c.start, c.animMs, now, animActive);
        HWND fg = GetForegroundWindow();
        bool fgIsTarget = fg && (fg == w || GetAncestor(fg, GA_ROOT) == w);
        bool focusWouldSteal = !wasFg || (fg && !fgIsTarget && fg != g_taskbar);
        if (due == MAC482_REVEAL_EARLY && !c.revealed) {
            Mac482RevealWindow(w, c.mode, c.addedLayer, c.origAlpha, c.origFlags, c.origKey);
            c.revealed = true;
            Mac482ClearRecord();
            if (focusWouldSteal && animActive) {
                MacGenieFinish(false);                 // no ActivateWindow: do not steal focus
                animActive = false;
                due = MAC482_REVEAL_NOW;               // complete the concealment this tick
            }
        }
        if (due == MAC482_REVEAL_NOW) {
            Mac482RevealNow(false);                    // idempotent; clears the record
            if (animActive) MacGenieFinish(wasFg && !focusWouldSteal);
            else if (wasFg && !focusWouldSteal && IsWindow(w) && !IsIconic(w) &&
                     GetForegroundWindow() != w)
                ActivateWindow(w);
            auto it = g_mac482Tracks.find(w);
            if (it != g_mac482Tracks.end() && it->second.state == MAC482_ANIMATING)
                Mac482AnimFinished(it->second, now);
        }
    }
    // Track cleanup + arming reconcile over cached windows.
    for (auto it = g_mac482Tracks.begin(); it != g_mac482Tracks.end();) {
        HWND w = it->first;
        DWORD pid = 0;
        if (!IsWindow(w) || !GetWindowThreadProcessId(w, &pid) || !Mac482SameWindow(it->second, pid))
            it = g_mac482Tracks.erase(it);
        else {
            if (it->second.state == MAC482_ANIMATING && !g_macGenie.active && !g_mac482Conceal.w)
                Mac482AnimFinished(it->second, now);   // warp ended; snapshot already consumed
            ++it;
        }
    }
    // Collect armed->restored candidates first so a bulk restore animates one.
    std::vector<HWND> candidates;
    bool candFg[64] = {};
    HWND fg = GetForegroundWindow();
    for (auto& kv : g_macSnapCache) {
        HWND w = kv.first;
        if (!IsWindow(w) || g_mac482Conceal.w == w) continue;
        Mac482Track* t = Mac482TrackFor(w);
        if (t->state == MAC482_ANIMATING && !g_macGenie.active && !g_mac482Conceal.w)
            Mac482AnimFinished(*t, now);               // warp ended between ticks
        if (t->state == MAC482_ARMED && !IsIconic(w) && candidates.size() < 64) {
            candFg[candidates.size()] = fg && (fg == w || GetAncestor(fg, GA_ROOT) == w);
            candidates.push_back(w);
        } else {
            Mac482Observe(w, false);
        }
    }
    if (!candidates.empty()) {
        int pick = Mac482PickBatch(candFg, (int)candidates.size());
        for (int i = 0; i < (int)candidates.size(); ++i) {
            if (i == pick) Mac482Observe(candidates[i], true);
            else {                                     // bulk: the rest restore plainly
                Mac482Track* t = Mac482TrackFor(candidates[i]);
                t->state = MAC482_IDLE;
            }
        }
    }
    // Timer cadence: fast while armed/animating, slow otherwise.
    bool fast = g_mac482Conceal.w != nullptr;
    if (!fast) for (auto& kv : g_mac482Tracks)
        if (kv.second.state == MAC482_ARMED || kv.second.state == MAC482_ANIMATING) { fast = true; break; }
    int want = fast ? 16 : 50;
    if (g_mac482Wnd && want != g_mac482TimerMs) {
        g_mac482TimerMs = want;
        SetTimer(g_mac482Wnd, MAC482_TIMER_ID, (UINT)want, nullptr);
    }
}
static void CALLBACK Mac482WinEventProc(HWINEVENTHOOK, DWORD ev, HWND hwnd,
                                        LONG idObj, LONG idChild, DWORD, DWORD) {
    if (!hwnd || !IsWindow(hwnd)) return;
    if (ev != EVENT_SYSTEM_FOREGROUND && (idObj != OBJID_WINDOW || idChild != CHILDID_SELF)) return;
    // Perf gate: state-change/foreground fire system-wide; only windows with
    // a cached snapshot or an existing track can ever trigger.
    if (g_macSnapCache.find(hwnd) == g_macSnapCache.end() &&
        g_mac482Tracks.find(hwnd) == g_mac482Tracks.end())
        return;
    Mac482Observe(hwnd, true);
    Mac482PollTick();                                  // watchdog + cadence, same UI thread
}
static LRESULT CALLBACK Mac482WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_TIMER && w == MAC482_TIMER_ID) { Mac482PollTick(); return 0; }
    if (m == WM_QUERYENDSESSION || m == WM_ENDSESSION) { Mac482RevealNow(false); return TRUE; }
    return DefWindowProcW(h, m, w, l);
}
static bool Mac482RestoreHookStart() {
    Mac482RestorePersisted();                          // repair any force-kill stranding first
    if (g_mac482Wnd) return true;                      // idempotent
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc); wc.lpfnWndProc = Mac482WndProc; wc.hInstance = g_inst;
    wc.lpszClassName = CLS_MAC482;
    RegisterClassExW(&wc);
    g_mac482Wnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, CLS_MAC482, L"",
                                  WS_POPUP, 0, 0, 8, 8, nullptr, nullptr, g_inst, nullptr);
    if (!g_mac482Wnd) return false;
    const DWORD events[4] = { EVENT_OBJECT_STATECHANGE, EVENT_SYSTEM_FOREGROUND,
                              EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND };
    for (int i = 0; i < 4; ++i)
        g_mac482Hooks[i] = SetWinEventHook(events[i], events[i], nullptr, Mac482WinEventProc,
                                           0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    g_mac482TimerMs = 50;
    SetTimer(g_mac482Wnd, MAC482_TIMER_ID, 50, nullptr);
    return true;
}
static void Mac482RestoreHookStop() {
    for (int i = 0; i < 4; ++i)
        if (g_mac482Hooks[i]) { UnhookWinEvent(g_mac482Hooks[i]); g_mac482Hooks[i] = nullptr; }
    if (g_mac482Conceal.w) {                           // never leave a window concealed
        HWND w = g_mac482Conceal.w;
        bool wasFg = g_mac482Conceal.wasForeground;
        Mac482RevealNow(false);
        if (g_macGenie.active && g_macGenie.target == w) MacGenieFinish(wasFg);
        else if (wasFg && IsWindow(w) && !IsIconic(w)) ActivateWindow(w);
    }
    g_mac482Tracks.clear();
    if (g_mac482Wnd) { KillTimer(g_mac482Wnd, MAC482_TIMER_ID); DestroyWindow(g_mac482Wnd); g_mac482Wnd = nullptr; }
    g_mac482TimerMs = 0;
}

// ---- --shot simulated scene painters ---------------------------------------
// Simulated data only. Palette/font/DPI globals are pinned and restored.
struct Mac482ShotPalette {
    COLORREF bg, panel, control, hover, border, text, muted, accent, wallA, wallB, bar;
};
static const EraTheme* Mac482EraByKey(const wchar_t* key) {
    for (int i = 0; i < ThemeCount(); ++i)
        if (Mac482StrEqNoCase(g_eraThemes[i].key, key)) return &g_eraThemes[i];
    return &g_eraThemes[0];
}
// topRight for win95/xp (taskbar owns the bottom), bottom-left for mac scenes
// (clear of the centred Dock).
static void Mac482ShotCaption(Graphics& g, const wchar_t* scene, bool topRight = false) {
    std::wstring s = std::wstring(L"Simulated: ") + scene + L" - StarDesktop 4.82.0";
    int x = topRight ? MAC482_SHOT_W - 314 : 14;
    int y = topRight ? 14 : MAC482_SHOT_H - 40;
    FillRectRound(g, RGB(0x1C, 0x1C, 0x1E), x, y, 300, 26, 205);
    DrawTextC(g, s, RGB(0xF2, 0xF2, 0xF2), RectF((REAL)(x + 14), (REAL)y, 278, 26), 8.5f);
}
// Procedural minimize/maximize/close marks (no glyph-font dependence).
static void Mac482ShotWinButtons(Graphics& g, int x, int y, COLORREF col, bool xpStyle) {
    Pen pen(ToColor(col), 1.6f);
    g.DrawLine(&pen, x + 5, y + 14, x + 14, y + 14);                       // minimize
    g.DrawRectangle(&pen, x + 27, y + 5, 10, 10);                          // maximize
    int cx = x + (xpStyle ? 52 : 49);
    g.DrawLine(&pen, cx, y + 5, cx + 10, y + 15);                          // close
    g.DrawLine(&pen, cx + 10, y + 5, cx, y + 15);
}
static void Mac482ShotWallpaper(Graphics& g, COLORREF a, COLORREF b) {
    LinearGradientBrush br(Point(0, 0), Point(MAC482_SHOT_W, MAC482_SHOT_H), ToColor(a), ToColor(b));
    g.FillRectangle(&br, 0, 0, MAC482_SHOT_W, MAC482_SHOT_H);
    SolidBrush glow(Color(46, 255, 255, 255));
    g.FillEllipse(&glow, 820, -260, 720, 520);
    SolidBrush shade(Color(36, 0, 0, 0));
    g.FillEllipse(&shade, -240, 520, 760, 460);
}
static void Mac482ShotRoundRectPath(GraphicsPath& p, int x, int y, int w, int h, int r) {
    p.AddArc(x, y, 2 * r, 2 * r, 180, 90);
    p.AddArc(x + w - 2 * r, y, 2 * r, 2 * r, 270, 90);
    p.AddArc(x + w - 2 * r, y + h - 2 * r, 2 * r, 2 * r, 0, 90);
    p.AddArc(x, y + h - 2 * r, 2 * r, 2 * r, 90, 90);
    p.CloseFigure();
}
// Simulated app window (the "Notes" mock used by mac-menu/spotlight/genie).
static void Mac482ShotMockWindow(Graphics& g, int x, int y, int w, int h) {
    GraphicsPath shadow; Mac482ShotRoundRectPath(shadow, x + 4, y + 10, w, h, 12);
    SolidBrush sb(Color(70, 0, 0, 0)); g.FillPath(&sb, &shadow);
    GraphicsPath body; Mac482ShotRoundRectPath(body, x, y, w, h, 12);
    SolidBrush bb(ToColor(RGB(0xFA, 0xFA, 0xFA))); g.FillPath(&bb, &body);
    Pen bp(ToColor(RGB(0xC8, 0xC8, 0xCE)), 1.f); g.DrawPath(&bp, &body);
    FillRectC(g, RGB(0xEE, 0xEE, 0xF0), x + 1, y + 1, w - 2, 38);
    const COLORREF tl[3] = { RGB(0xFF, 0x5F, 0x57), RGB(0xFE, 0xBC, 0x2E), RGB(0x28, 0xC8, 0x40) };
    for (int i = 0; i < 3; ++i) { SolidBrush tb(ToColor(tl[i])); g.FillEllipse(&tb, (REAL)(x + 14 + i * 20), (REAL)(y + 13), 12.f, 12.f); }
    DrawTextC(g, L"Untitled - Notes (simulated)", RGB(0x3A, 0x3A, 0x3C),
              RectF((REAL)x, (REAL)y, (REAL)w, 40), 10.f, true, StringAlignmentCenter);
    DrawTextC(g, L"Weekly notes", RGB(0x1F, 0x1F, 0x1F),
              RectF((REAL)(x + 36), (REAL)(y + 58), (REAL)(w - 72), 30), 16.f, true);
    const int lineW[] = { 92, 96, 84, 95, 62, 0, 90, 97, 78, 45 };
    for (int i = 0; i < 10; ++i) {
        if (!lineW[i]) continue;
        FillRectRound(g, RGB(0xD8, 0xD8, 0xDE), x + 36, y + 104 + i * 26, (w - 72) * lineW[i] / 100, 10, 220);
    }
    FillRectC(g, RGB(0x0A, 0x84, 0xFF), x + 36, y + 104 + 10 * 26, 2, 18);   // caret
}
// Menu bar exactly as BarRender paints it (star/app/labels at sx+6/+32/+190,
// 28px, 10pt), labels placed via the real hit-rect geometry so the open
// menu aligns deterministically. openMenu = MAC_M_* index or -1.
static RECT Mac482ShotMenuBar(Graphics& g, const Mac482ShotPalette& p, int openMenu) {
    FillRectC(g, p.bar, 0, 0, MAC482_SHOT_W, 28, 238);
    FillRectC(g, p.border, 0, 27, MAC482_SHOT_W, 1, 160);
    static const int widths[5] = { 30, 34, 42, 60, 36 };   // MacMenuLabelRects fallbacks
    RECT rc[MAC_M_N];
    MacMenuRectsFromWidths(0, 28, widths, 18, rc);
    if (openMenu >= MAC_M_FILE && openMenu < MAC_M_N)
        FillRectRound(g, p.accent, rc[openMenu].left + 2, 3, rc[openMenu].right - rc[openMenu].left - 4, 22, 235);
    DrawTextC(g, L"\u2605", p.text, RectF(6, 0, 22, 28), 13.f, true, StringAlignmentCenter);
    DrawTextC(g, L"Notes", p.text, RectF(32, 0, 150, 28), 10.f, true);
    for (int i = 0; i < 5; ++i) {
        bool open = openMenu == MAC_M_FILE + i;
        DrawTextC(g, MacMenuLabel(MAC_M_FILE + i), open ? RGB(0xFF, 0xFF, 0xFF) : p.text,
                  RectF((REAL)(rc[MAC_M_FILE + i].left + 9), 0,
                        (REAL)(rc[MAC_M_FILE + i].right - rc[MAC_M_FILE + i].left), 28), 10.f, open);
    }
    // Right side: procedural status shapes + fixed simulated clock.
    Pen wp(ToColor(p.text), 1.6f);
    g.DrawArc(&wp, MAC482_SHOT_W - 252, 8, 18, 14, 210, 120);
    g.DrawArc(&wp, MAC482_SHOT_W - 248, 11, 10, 9, 210, 120);
    SolidBrush dot(ToColor(p.text)); g.FillEllipse(&dot, (REAL)(MAC482_SHOT_W - 245), 19.f, 4.f, 4.f);
    Pen bat(ToColor(p.muted), 1.f);
    g.DrawRectangle(&bat, MAC482_SHOT_W - 222, 9, 24, 11);
    FillRectC(g, RGB(0x28, 0xC8, 0x40), MAC482_SHOT_W - 220, 11, 17, 7);
    DrawTextC(g, L"Tue 9:41 AM", p.text, RectF((REAL)(MAC482_SHOT_W - 188), 0, 172, 28),
              10.f, false, StringAlignmentFar);
    return rc[MAC_M_FILE];
}
// Dock with procedural icons; returns the highlighted icon rect (genie target).
static RECT Mac482ShotDock(Graphics& g, int highlight) {
    const int n = 8, icon = 52, gap = 10, pad = 12;
    int w = pad * 2 + n * icon + (n - 1) * gap, h = icon + pad * 2;
    int x = (MAC482_SHOT_W - w) / 2, y = MAC482_SHOT_H - h - 12;
    GraphicsPath shelf; Mac482ShotRoundRectPath(shelf, x, y, w, h, 18);
    SolidBrush sb(Color(150, 245, 245, 247)); g.FillPath(&sb, &shelf);
    Pen sp(Color(120, 255, 255, 255), 1.f); g.DrawPath(&sp, &shelf);
    static const COLORREF cols[8] = { RGB(0x0A,0x84,0xFF), RGB(0xFF,0x9F,0x0A), RGB(0x30,0xD1,0x58),
                                      RGB(0xBF,0x5A,0xF2), RGB(0xFF,0x37,0x5F), RGB(0x64,0xD2,0xFF),
                                      RGB(0xFF,0xD6,0x0A), RGB(0x8E,0x8E,0x93) };
    static const wchar_t* glyph[8] = { L"N", L"M", L"C", L"P", L"S", L"@", L"T", L"*" };
    RECT hi = {};
    for (int i = 0; i < n; ++i) {
        int ix = x + pad + i * (icon + gap), iy = y + pad - (i == highlight ? 8 : 0);
        int sz = icon + (i == highlight ? 14 : 0);
        if (i == highlight) { ix -= 7; }
        LinearGradientBrush br(Point(ix, iy), Point(ix, iy + sz),
                               ToColor(cols[i]), ToColor(RGB(GetRValue(cols[i]) * 2 / 3,
                                                              GetGValue(cols[i]) * 2 / 3,
                                                              GetBValue(cols[i]) * 2 / 3)));
        GraphicsPath ip; Mac482ShotRoundRectPath(ip, ix, iy, sz, sz, 12);
        g.FillPath(&br, &ip);
        DrawTextC(g, glyph[i], RGB(0xFF, 0xFF, 0xFF),
                  RectF((REAL)ix, (REAL)iy, (REAL)sz, (REAL)sz), 17.f, true, StringAlignmentCenter);
        if (i == 0 || i == 2 || i == highlight) {      // running dots
            SolidBrush db(Color(200, 60, 60, 64));
            g.FillEllipse(&db, (REAL)(x + pad + i * (icon + gap) + icon / 2 - 2), (REAL)(y + h - 7), 4.f, 4.f);
        }
        if (i == highlight) hi = { ix, iy, ix + sz, iy + sz };
    }
    return hi;
}
static void Mac482ShotDesktopIcons(Graphics& g) {
    static const wchar_t* names[2] = { L"Documents", L"Pictures" };
    for (int i = 0; i < 2; ++i) {
        int x = MAC482_SHOT_W - 104, y = 52 + i * 96;
        FillRectRound(g, RGB(0x64, 0xB5, 0xF6), x + 8, y + 8, 56, 42, 235);
        FillRectRound(g, RGB(0x42, 0xA5, 0xF5), x + 8, y, 26, 14, 235);
        FillRectRound(g, RGB(0x1C, 0x1C, 0x1E), x - 2, y + 54, 76, 18, 120);
        DrawTextC(g, names[i], RGB(0xFF, 0xFF, 0xFF), RectF((REAL)(x - 2), (REAL)(y + 54), 76, 18),
                  8.5f, false, StringAlignmentCenter);
    }
}
static void Mac482ShotSceneMacMenu(Graphics& g, const Mac482ShotPalette& p) {
    Mac482ShotWallpaper(g, p.wallA, p.wallB);
    Mac482ShotDesktopIcons(g);
    Mac482ShotMockWindow(g, 330, 150, 620, 430);
    RECT fileRc = Mac482ShotMenuBar(g, p, MAC_M_FILE);
    // Open File menu: MacBuildMenu(MAC_M_FILE) items, first row hovered.
    static const wchar_t* items[] = { L"New File Manager Window", L"New Folder on Desktop",
                                      L"New Text Document", L"Open Terminal", nullptr,
                                      L"Search (Spotlight)...", L"UltraSearch (all drives)...", nullptr,
                                      L"Close Window", L"StarDesktop Settings..." };
    const int rowH = 26, sepH = 11, mw = 292;
    int mh = 12;
    for (const wchar_t* it : items) mh += it ? rowH : sepH;
    int mx = fileRc.left + 4, my = 30;
    GraphicsPath shadow; Mac482ShotRoundRectPath(shadow, mx + 3, my + 6, mw, mh, 10);
    SolidBrush sb(Color(80, 0, 0, 0)); g.FillPath(&sb, &shadow);
    GraphicsPath menu; Mac482ShotRoundRectPath(menu, mx, my, mw, mh, 10);
    SolidBrush mb(Color(242, 250, 250, 252)); g.FillPath(&mb, &menu);
    Pen mp(ToColor(p.border), 1.f); g.DrawPath(&mp, &menu);
    int y = my + 6;
    for (int i = 0; i < 10; ++i) {
        if (!items[i]) { FillRectC(g, p.border, mx + 14, y + sepH / 2, mw - 28, 1, 150); y += sepH; continue; }
        if (i == 0) FillRectRound(g, p.accent, mx + 5, y + 1, mw - 10, rowH - 2, 235);
        DrawTextC(g, items[i], i == 0 ? RGB(0xFF, 0xFF, 0xFF) : p.text,
                  RectF((REAL)(mx + 16), (REAL)y, (REAL)(mw - 32), (REAL)rowH), 10.f);
        y += rowH;
    }
    Mac482ShotDock(g, -1);
    Mac482ShotCaption(g, L"mac-menu");
}
static void Mac482ShotSceneMacGenie(Graphics& g, const Mac482ShotPalette& p) {
    Mac482ShotWallpaper(g, p.wallA, p.wallB);
    Mac482ShotDesktopIcons(g);
    Mac482ShotMenuBar(g, p, -1);
    RECT dst = Mac482ShotDock(g, 0);                   // Notes icon, magnified
    RECT src = { 330, 140, 950, 570 };
    Pen ghost(Color(150, 255, 255, 255), 1.4f);
    ghost.SetDashStyle(DashStyleDash);
    g.DrawRectangle(&ghost, (int)src.left, (int)src.top, (int)(src.right - src.left), (int)(src.bottom - src.top));
    DrawTextC(g, L"restore target (simulated)", RGB(0xFF, 0xFF, 0xFF),
              RectF((REAL)src.left, (REAL)(src.top - 26), 320, 22), 9.5f);
    // Simulated snapshot, warped with the real slice geometry at t=0.45,
    // restoring (dock -> window), exactly as MacGenieRender draws it.
    Bitmap snap(src.right - src.left, src.bottom - src.top, PixelFormat32bppARGB);
    {
        Graphics sg(&snap);
        sg.SetSmoothingMode(SmoothingModeAntiAlias);
        sg.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        Mac482ShotMockWindow(sg, 0, 0, src.right - src.left, src.bottom - src.top);
    }
    const double t = 0.45;
    ColorMatrix cm = {};
    cm.m[0][0] = cm.m[1][1] = cm.m[2][2] = 1.0f;
    cm.m[3][3] = MacGenieAlpha(t, false) / 255.0f;
    cm.m[4][4] = 1.0f;
    ImageAttributes ia;
    ia.SetColorMatrix(&cm, ColorMatrixFlagsDefault, ColorAdjustTypeBitmap);
    g.SetInterpolationMode(InterpolationModeBilinear);
    for (int k = 0; k < MAC_GENIE_SLICES; ++k) {
        MacQuad q = MacGenieSliceQuad(t, k, MAC_GENIE_SLICES, src, dst, false);
        Point dest[3] = { { q.p[0].x, q.p[0].y }, { q.p[1].x, q.p[1].y }, { q.p[3].x, q.p[3].y } };
        int snapH = src.bottom - src.top;
        int sy = snapH * k / MAC_GENIE_SLICES;
        int sh = snapH * (k + 1) / MAC_GENIE_SLICES - sy;
        if (sh < 1) sh = 1;
        g.DrawImage(&snap, dest, 3, 0, sy, src.right - src.left, sh, UnitPixel, &ia);
    }
    DrawTextC(g, L"reverse Genie, t = 0.45", RGB(0xFF, 0xFF, 0xFF),
              RectF(330, 586, 400, 24), 10.f, true);
    Mac482ShotCaption(g, L"mac-genie");
}
static void Mac482ShotSceneMacSpotlight(Graphics& g, const Mac482ShotPalette& p) {
    Mac482ShotWallpaper(g, p.wallA, p.wallB);
    Mac482ShotMockWindow(g, 330, 300, 620, 380);
    FillRectC(g, RGB(0x10, 0x14, 0x20), 0, 0, MAC482_SHOT_W, MAC482_SHOT_H, 70);   // dim behind pill
    Mac482ShotMenuBar(g, p, -1);
    Mac482ShotDock(g, -1);
    // Real pill geometry + MacSpotPaint row metrics, simulated rows.
    MacSpotGeom geom = MacSpotLayout(MAC482_SHOT_W, MAC482_SHOT_H, 5, 100);
    int x = geom.win.left, y = geom.win.top, w = geom.win.right - geom.win.left;
    int h = geom.win.bottom - geom.win.top;
    GraphicsPath shadow; Mac482ShotRoundRectPath(shadow, x + 4, y + 12, w, h, 16);
    SolidBrush sb(Color(90, 0, 0, 0)); g.FillPath(&sb, &shadow);
    GraphicsPath pill; Mac482ShotRoundRectPath(pill, x, y, w, h, 16);
    SolidBrush pb(Color(246, 250, 250, 252)); g.FillPath(&pb, &pill);
    Pen pp(ToColor(p.border), 1.f); g.DrawPath(&pp, &pill);
    Pen mag(ToColor(p.muted), 2.4f);                   // procedural magnifier
    g.DrawEllipse(&mag, x + 22, y + geom.pillH / 2 - 11, 20, 20);
    g.DrawLine(&mag, x + 38, y + geom.pillH / 2 + 5, x + 47, y + geom.pillH / 2 + 14);
    DrawTextC(g, L"notes", p.text, RectF((REAL)(x + 58), (REAL)y, (REAL)(w - 90), (REAL)geom.pillH), 19.f);
    FillRectC(g, p.accent, x + 58 + 62, y + geom.pillH / 2 - 13, 2, 26);          // caret
    FillRectC(g, p.border, x + 16, y + geom.pillH, w - 32, 1);
    struct Row { const wchar_t* name; const wchar_t* detail; COLORREF col; const wchar_t* glyph; };
    static const Row rows[5] = {
        { L"Notes", L"Application", RGB(0xFF, 0xD6, 0x0A), L"N" },
        { L"Meeting notes.txt", L"Documents", RGB(0x0A, 0x84, 0xFF), L"T" },
        { L"Notes", L"Folder", RGB(0x64, 0xB5, 0xF6), L"F" },
        { L"Notepad", L"Application", RGB(0x30, 0xD1, 0x58), L"N" },
        { L"notes = 42", L"Calculator", RGB(0xBF, 0x5A, 0xF2), L"=" },
    };
    for (int i = 0; i < 5; ++i) {
        int ry = y + geom.pillH + 5 + i * geom.rowH;
        bool sel = i == 0;
        if (sel) FillRectRound(g, p.accent, x + 8, ry + 2, w - 16, geom.rowH - 4, 235);
        GraphicsPath ip; Mac482ShotRoundRectPath(ip, x + 18, ry + (geom.rowH - 24) / 2, 24, 24, 6);
        SolidBrush ib(ToColor(rows[i].col)); g.FillPath(&ib, &ip);
        DrawTextC(g, rows[i].glyph, RGB(0xFF, 0xFF, 0xFF),
                  RectF((REAL)(x + 18), (REAL)(ry + (geom.rowH - 24) / 2), 24, 24),
                  10.f, true, StringAlignmentCenter);
        DrawTextC(g, rows[i].name, sel ? RGB(0xFF, 0xFF, 0xFF) : p.text,
                  RectF((REAL)(x + 54), (REAL)ry, (REAL)(w - 54 - 16 - 180), (REAL)geom.rowH), 11.5f, sel);
        DrawTextC(g, rows[i].detail, sel ? RGB(0xFF, 0xFF, 0xFF) : p.muted,
                  RectF((REAL)(x + w - 16 - 180), (REAL)ry, 180, (REAL)geom.rowH),
                  9.5f, false, StringAlignmentFar);
    }
    Mac482ShotCaption(g, L"mac-spotlight");
}
static void Mac482ShotBevel(Graphics& g, int x, int y, int w, int h, bool sunken) {
    COLORREF face = RGB(0xC0, 0xC0, 0xC0);
    FillRectC(g, face, x, y, w, h);
    COLORREF tl = sunken ? RGB(0x40, 0x40, 0x40) : RGB(0xFF, 0xFF, 0xFF);
    COLORREF tl2 = sunken ? RGB(0x80, 0x80, 0x80) : RGB(0xDF, 0xDF, 0xDF);
    COLORREF br = sunken ? RGB(0xFF, 0xFF, 0xFF) : RGB(0x40, 0x40, 0x40);
    COLORREF br2 = sunken ? RGB(0xDF, 0xDF, 0xDF) : RGB(0x80, 0x80, 0x80);
    FillRectC(g, tl, x, y, w, 1); FillRectC(g, tl, x, y, 1, h);
    FillRectC(g, tl2, x + 1, y + 1, w - 2, 1); FillRectC(g, tl2, x + 1, y + 1, 1, h - 2);
    FillRectC(g, br, x, y + h - 1, w, 1); FillRectC(g, br, x + w - 1, y, 1, h);
    FillRectC(g, br2, x + 1, y + h - 2, w - 2, 1); FillRectC(g, br2, x + w - 2, y + 1, 1, h - 2);
}
static void Mac482ShotSceneWin95(Graphics& g, const Mac482ShotPalette& p) {
    FillRectC(g, p.wallA, 0, 0, MAC482_SHOT_W, MAC482_SHOT_H);       // classic teal
    static const wchar_t* icons[3] = { L"This PC", L"Recycle Bin", L"Documents" };
    for (int i = 0; i < 3; ++i) {
        int x = 28, y = 24 + i * 92;
        Mac482ShotBevel(g, x + 12, y, 44, 36, false);
        DrawTextC(g, i == 0 ? L"PC" : (i == 1 ? L"RB" : L"DOC"), RGB(0x00, 0x00, 0x80),
                  RectF((REAL)(x + 12), (REAL)y, 44, 36), 11.f, true, StringAlignmentCenter);
        DrawTextC(g, icons[i], RGB(0xFF, 0xFF, 0xFF), RectF((REAL)x, (REAL)(y + 40), 72, 18),
                  8.5f, false, StringAlignmentCenter);
    }
    int wx = 300, wy = 130, ww = 680, wh = 460;
    Mac482ShotBevel(g, wx, wy, ww, wh, false);
    FillRectC(g, p.accent, wx + 3, wy + 3, ww - 6, 24);              // navy title
    DrawTextC(g, L"Welcome (simulated)", RGB(0xFF, 0xFF, 0xFF),
              RectF((REAL)(wx + 10), (REAL)(wy + 3), (REAL)(ww - 90), 24), 10.f, true);
    for (int i = 0; i < 3; ++i) Mac482ShotBevel(g, wx + ww - 72 + i * 22, wy + 5, 20, 20, false);
    Mac482ShotWinButtons(g, wx + ww - 72, wy + 5, RGB(0x00, 0x00, 0x00), false);
    DrawTextC(g, L"File    Edit    View    Help", RGB(0x00, 0x00, 0x00),
              RectF((REAL)(wx + 10), (REAL)(wy + 32), 400, 22), 10.f);
    Mac482ShotBevel(g, wx + 10, wy + 58, ww - 20, wh - 96, true);    // sunken client
    FillRectC(g, RGB(0xFF, 0xFF, 0xFF), wx + 12, wy + 60, ww - 24, wh - 100);
    DrawTextC(g, L"Windows 95 era theme (simulated)", RGB(0x00, 0x00, 0x00),
              RectF((REAL)(wx + 30), (REAL)(wy + 80), (REAL)(ww - 60), 28), 14.f, true);
    for (int i = 0; i < 6; ++i)
        FillRectC(g, RGB(0xC8, 0xC8, 0xC8), wx + 30, wy + 126 + i * 24, (ww - 90) * (90 - i * 7) / 100, 10);
    Mac482ShotBevel(g, wx + 10, wy + wh - 34, ww - 20, 24, true);    // status bar
    DrawTextC(g, L"Ready", RGB(0x00, 0x00, 0x00), RectF((REAL)(wx + 18), (REAL)(wy + wh - 34), 200, 24), 9.f);
    int by = MAC482_SHOT_H - 32;                                     // taskbar
    FillRectC(g, RGB(0xC0, 0xC0, 0xC0), 0, by, MAC482_SHOT_W, 32);
    FillRectC(g, RGB(0xDF, 0xDF, 0xDF), 0, by, MAC482_SHOT_W, 1);
    Mac482ShotBevel(g, 4, by + 4, 86, 24, false);
    const COLORREF flag[4] = { RGB(0xF2,0x50,0x22), RGB(0x7F,0xBA,0x00), RGB(0x00,0xA4,0xEF), RGB(0xFF,0xB9,0x00) };
    for (int i = 0; i < 4; ++i) FillRectC(g, flag[i], 12 + (i % 2) * 9, by + 9 + (i / 2) * 8, 8, 7);
    DrawTextC(g, L"Start", RGB(0x00, 0x00, 0x00), RectF(34, (REAL)(by + 4), 52, 24), 10.5f, true);
    Mac482ShotBevel(g, 98, by + 4, 210, 24, true);                   // active task button
    DrawTextC(g, L"Welcome (simulated)", RGB(0x00, 0x00, 0x00), RectF(110, (REAL)(by + 4), 190, 24), 9.5f, true);
    Mac482ShotBevel(g, MAC482_SHOT_W - 118, by + 4, 114, 24, true);  // tray
    DrawTextC(g, L"9:41 AM", RGB(0x00, 0x00, 0x00),
              RectF((REAL)(MAC482_SHOT_W - 118), (REAL)(by + 4), 114, 24),
              9.5f, false, StringAlignmentCenter);
    Mac482ShotCaption(g, L"win95", true);
}
static void Mac482ShotSceneXp(Graphics& g, const Mac482ShotPalette& p) {
    LinearGradientBrush sky(Point(0, 0), Point(0, 520), ToColor(p.wallA), ToColor(p.wallB));
    g.FillRectangle(&sky, 0, 0, MAC482_SHOT_W, MAC482_SHOT_H);
    SolidBrush hill(ToColor(RGB(0x5C, 0xA8, 0x3C)));                 // Bliss-like hills, procedural
    g.FillEllipse(&hill, -260, 430, 980, 520);
    SolidBrush hill2(ToColor(RGB(0x74, 0xBC, 0x4E)));
    g.FillEllipse(&hill2, 560, 500, 980, 480);
    SolidBrush cloud(Color(190, 255, 255, 255));
    g.FillEllipse(&cloud, 180, 90, 220, 56); g.FillEllipse(&cloud, 860, 140, 260, 64);
    int wx = 320, wy = 120, ww = 640, wh = 440;
    GraphicsPath shadow; Mac482ShotRoundRectPath(shadow, wx + 5, wy + 10, ww, wh, 10);
    SolidBrush sb(Color(80, 0, 0, 0)); g.FillPath(&sb, &shadow);
    FillRectC(g, RGB(0xEC, 0xE9, 0xD8), wx, wy + 30, ww, wh - 30);
    LinearGradientBrush title(Point(wx, wy), Point(wx, wy + 34),
                              ToColor(RGB(0x3A, 0x93, 0xFF)), ToColor(RGB(0x00, 0x4E, 0xC8)));
    GraphicsPath tp; Mac482ShotRoundRectPath(tp, wx, wy, ww, 40, 10);
    g.FillPath(&title, &tp);
    FillRectC(g, RGB(0x00, 0x4E, 0xC8), wx, wy + 30, ww, 6);
    DrawTextC(g, L"Welcome (simulated)", RGB(0xFF, 0xFF, 0xFF),
              RectF((REAL)(wx + 12), (REAL)wy, (REAL)(ww - 120), 34), 11.f, true);
    const COLORREF btns[3] = { RGB(0x3A,0x6E,0xC8), RGB(0x3A,0x6E,0xC8), RGB(0xD8,0x4A,0x32) };
    for (int i = 0; i < 3; ++i) {
        GraphicsPath bp; Mac482ShotRoundRectPath(bp, wx + ww - 84 + i * 26, wy + 6, 23, 23, 5);
        SolidBrush bb(ToColor(btns[i])); g.FillPath(&bb, &bp);
        Pen bpen(Color(200, 255, 255, 255), 1.f); g.DrawPath(&bpen, &bp);
    }
    Mac482ShotWinButtons(g, wx + ww - 84, wy + 6, RGB(0xFF, 0xFF, 0xFF), true);
    FillRectC(g, RGB(0xFF, 0xFF, 0xFF), wx + 14, wy + 52, ww - 28, wh - 84);
    DrawTextC(g, L"Windows XP era theme (simulated)", RGB(0x00, 0x3C, 0x8C),
              RectF((REAL)(wx + 34), (REAL)(wy + 76), (REAL)(ww - 68), 30), 15.f, true);
    for (int i = 0; i < 7; ++i)
        FillRectRound(g, RGB(0xD4, 0xDC, 0xEC), wx + 34, wy + 124 + i * 26, (ww - 110) * (92 - i * 6) / 100, 11, 230);
    int by = MAC482_SHOT_H - 40;                                     // Luna taskbar
    LinearGradientBrush bar(Point(0, by), Point(0, MAC482_SHOT_H),
                            ToColor(RGB(0x3A, 0x7B, 0xD5)), ToColor(RGB(0x1C, 0x4E, 0xB8)));
    g.FillRectangle(&bar, 0, by, MAC482_SHOT_W, 40);
    LinearGradientBrush start(Point(0, by), Point(0, MAC482_SHOT_H),
                              ToColor(RGB(0x7C, 0xC2, 0x4E)), ToColor(RGB(0x3E, 0x8C, 0x2E)));
    GraphicsPath sp; Mac482ShotRoundRectPath(sp, -14, by + 1, 132, 38, 14);
    g.FillPath(&start, &sp);
    const COLORREF flag[4] = { RGB(0xF2,0x50,0x22), RGB(0x7F,0xBA,0x00), RGB(0x00,0xA4,0xEF), RGB(0xFF,0xB9,0x00) };
    for (int i = 0; i < 4; ++i) FillRectC(g, flag[i], 14 + (i % 2) * 10, by + 11 + (i / 2) * 9, 9, 8);
    DrawTextC(g, L"start", RGB(0xFF, 0xFF, 0xFF), RectF(40, (REAL)by, 70, 40), 15.f, true);
    GraphicsPath task; Mac482ShotRoundRectPath(task, 132, by + 5, 220, 30, 6);
    SolidBrush tb(Color(120, 20, 60, 140)); g.FillPath(&tb, &task);
    DrawTextC(g, L"Welcome (simulated)", RGB(0xFF, 0xFF, 0xFF), RectF(146, (REAL)(by + 5), 196, 30), 10.f, true);
    LinearGradientBrush tray(Point(MAC482_SHOT_W - 150, by), Point(MAC482_SHOT_W - 150, MAC482_SHOT_H),
                             ToColor(RGB(0x2E, 0x9B, 0xE8)), ToColor(RGB(0x1A, 0x6E, 0xC8)));
    g.FillRectangle(&tray, MAC482_SHOT_W - 150, by, 150, 40);
    DrawTextC(g, L"9:41 AM", RGB(0xFF, 0xFF, 0xFF),
              RectF((REAL)(MAC482_SHOT_W - 150), (REAL)by, 150, 40), 10.f, false, StringAlignmentCenter);
    Mac482ShotCaption(g, L"xp", true);
}
static void Mac482ShotReport(const wchar_t* msg) {
    OutputDebugStringW(msg);
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    if (h && h != INVALID_HANDLE_VALUE) {
        DWORD wr = 0;
        int need = WideCharToMultiByte(CP_UTF8, 0, msg, -1, nullptr, 0, nullptr, nullptr);
        if (need > 1) {
            std::vector<char> b((size_t)need);
            WideCharToMultiByte(CP_UTF8, 0, msg, -1, b.data(), need, nullptr, nullptr);
            WriteFile(h, b.data(), (DWORD)(need - 1), &wr, nullptr);
        }
    }
}
// Render one simulated scene to a PNG. 0 ok, 2 unknown scene, 3 save failed,
// 4 bad arguments. Owns its GDI+ startup; safe before the shell starts.
static int Mac482ShotMain(const wchar_t* scene, const wchar_t* file) {
    if (!scene || !scene[0] || !file || !file[0]) {
        Mac482ShotReport(L"usage: StarDesktop.exe --shot <mac-menu|mac-genie|mac-spotlight|win95|xp> <file.png>\r\n");
        return 4;
    }
    int id = Mac482SceneId(scene);
    if (id < 0) {
        Mac482ShotReport(L"--shot: unknown scene (mac-menu, mac-genie, mac-spotlight, win95, xp)\r\n");
        return 2;
    }
    ULONG_PTR tok = 0; GdiplusStartupInput gi;
    if (GdiplusStartup(&tok, &gi, nullptr) != Ok) return 3;
    int rc = 3;
    {
        // Pin the globals the painters read; restore exactly afterwards.
        COLORREF savePal[7] = { C_BG, C_PANEL, C_CONTROL, C_HOVER, C_BORDER, C_TEXT, C_MUTED };
        COLORREF saveAccent = C_ACCENT;
        std::wstring saveFont = g_themeFont;
        int saveDpi = g_dpiY;
        const EraTheme* mac = Mac482EraByKey(L"macos-light");
        const EraTheme* era = id == MAC482_SCENE_WIN95 ? Mac482EraByKey(L"win95")
                            : id == MAC482_SCENE_XP ? Mac482EraByKey(L"xp-blue") : mac;
        C_BG = RGB(0xF3, 0xF3, 0xF3); C_PANEL = RGB(0xFA, 0xFA, 0xFA);
        C_CONTROL = RGB(0xE9, 0xE9, 0xEB); C_HOVER = RGB(0xDA, 0xDA, 0xDF);
        C_BORDER = RGB(0xC8, 0xC8, 0xCE); C_TEXT = RGB(0x1F, 0x1F, 0x1F);
        C_MUTED = RGB(0x66, 0x66, 0x6B); C_ACCENT = era->accent;
        g_themeFont = L"Segoe UI"; g_dpiY = 96;
        Mac482ShotPalette p;
        p.bg = C_BG; p.panel = C_PANEL; p.control = C_CONTROL; p.hover = C_HOVER;
        p.border = C_BORDER; p.text = C_TEXT; p.muted = C_MUTED; p.accent = era->accent;
        p.wallA = era->wallA; p.wallB = era->wallB; p.bar = era->barCustom;
        Bitmap bmp(MAC482_SHOT_W, MAC482_SHOT_H, PixelFormat32bppARGB);
        if (bmp.GetLastStatus() == Ok) {
            Graphics g(&bmp);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
            switch (id) {
            case MAC482_SCENE_MAC_MENU: Mac482ShotSceneMacMenu(g, p); break;
            case MAC482_SCENE_MAC_GENIE: Mac482ShotSceneMacGenie(g, p); break;
            case MAC482_SCENE_MAC_SPOTLIGHT: Mac482ShotSceneMacSpotlight(g, p); break;
            case MAC482_SCENE_WIN95: Mac482ShotSceneWin95(g, p); break;
            case MAC482_SCENE_XP: Mac482ShotSceneXp(g, p); break;
            }
            rc = SavePng(&bmp, std::wstring(file)) ? 0 : 3;
        }
        C_BG = savePal[0]; C_PANEL = savePal[1]; C_CONTROL = savePal[2]; C_HOVER = savePal[3];
        C_BORDER = savePal[4]; C_TEXT = savePal[5]; C_MUTED = savePal[6]; C_ACCENT = saveAccent;
        g_themeFont = saveFont; g_dpiY = saveDpi;
    }
    GdiplusShutdown(tok);
    if (rc != 0) Mac482ShotReport(L"--shot: could not save PNG (check the output path)\r\n");
    return rc;
}
// wWinMain helper: true when --shot was present (exitCode set, caller returns
// it); false when absent (normal startup). A malformed --shot is present
// with exitCode 4, so it never falls through into starting the shell.
static bool Mac482ShotTryCommandLine(const wchar_t* cmdLine, int* exitCode) {
    if (exitCode) *exitCode = 0;
    if (!cmdLine) return false;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(cmdLine, &argc);
    if (!argv) return false;
    int si = -1, fi = -1; bool malformed = false;
    bool found = Mac482ShotParseArgv(argc, (const wchar_t* const*)argv, &si, &fi, &malformed);
    int rc = 0;
    if (found) rc = Mac482ShotMain(argv[si], argv[fi]);
    else if (malformed) rc = Mac482ShotMain(nullptr, nullptr);
    LocalFree(argv);
    if (exitCode) *exitCode = rc;
    return found || malformed;
}
#endif  // MAC482_PURE_ONLY
