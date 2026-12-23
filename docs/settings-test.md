# Settings inventory & function test (4.83.0; feature set = 4.82.1, inventory as of 4.82.0)

StarDesktop's settings were inventoried from the code (Settings-window rows in
`ST_ROWS`, the hotkey table `HK_TABLE`, and every `RegGetDword` / `RegSetDword`
/ `RegGetStr` / `RegSetStr` key in `main.cpp` + `feat_*.h` — 236 literal
registry keys plus 45 hotkey keys), deduplicated, and classified. The
function test lives in `feat_v479_settings.h`, runs as part of `--self-test`,
and can be run any time from the launcher with `:settingstest`.

## How the test works (non-destructive)

1. Snapshot: every value under `HKCU\Software\StarDesktop` (name, type, raw
   bytes — including which values are **absent**) and the autostart
   `...\CurrentVersion\Run` "StarDesktop" value, plus all in-memory globals
   the settings touch.
2. Each setting is driven to a non-default / alternate value **through the
   same code path the UI uses** (`ST_ApplyToggle` / `ST_ApplyCycle` for
   Settings rows, `HKSet` / `HKClear` for hotkeys), the in-memory state
   (`ST_Value` / globals) and the persisted registry value are asserted, then
   it is driven back and restoration is asserted. Toggles are flipped both
   ways; choices/steppers are walked through **every** value in the cycle
   (boundary + all alternates) back to the start.
3. Registry-backed settings that live outside the Settings window are written
   at an alternate and a boundary value through the persistence layer every
   apply path uses (`RegSetDword`/`RegGetDword`, `RegSetStr`/`RegGetStr`) and
   read back exactly. This asserts persistence, not live effect — see the
   untestable list for effects that cannot be exercised under Wine.
4. A scope guard restores the registry snapshot and globals on **every** exit
   path (deleting values the test created, rewriting values it changed,
   re-applying bar/theme/desktop state, reconciling virtual-desktop window
   visibility, stopping any listener/dimming the test started). The test then
   verifies the registry matches the snapshot byte-for-byte. It must not leave
   the profile altered under Wine or on real Windows.

Safety guards inside the test: the update-check URL is cleared in memory while
the test runs so toggling UpdateCheck cannot start a live network check; the
Remote Companion listener is stopped again immediately after its row is
tested; dimming is stopped after its checks.

## Inventory & coverage

| Group | Inventoried | Function-tested | How |
|---|---|---|---|
| Settings window — General (13 settings; 2 buttons are actions) | 13 | 13 | UI apply path, full cycle |
| Settings window — Taskbar | 6 | 6 | UI apply path, full cycle |
| Settings window — Desktop (22 settings; 5 buttons are actions) | 22 | 21 | UI apply path; auto-allow-location excluded (below) |
| Hotkey bindings (Keys tab) | 45 | 45 | rebind (Shift+Ctrl+F24) → clear → restore exact original incl. "shipped default" |
| Registry settings outside the Settings window (DWORD) | 71 | 71 | alternate + boundary persistence round-trip |
| Registry settings outside the Settings window (string) | 13 | 13 | alternate + empty persistence round-trip |
| **Total inventoried user-facing settings** | **170** | **169** | + 4 dim-default sub-checks (4.82.0: +ReplOn/ReplIntervalMin, MacGenieExternal/MacGenieExternalHide, ReplPeers/ReplHostId/ReplTokens482) |

Settings-window settings tested: theme mode, accent-follow, do-not-disturb,
taskbar previews, launcher previews, drag-snap, file-manager mode, language,
menu size, Recent strip size, UI layout (all 7), taskbar size (all 6),
taskbar position, auto-hide, taskbar transparency, taskbar colours, virtual
desktop count (1–9), auto-restart, hang-restart, safe shell extensions, icon
overlays, update check, Dynamic Island, Alt+Tab Flip3D, Metro desktop tiles,
power guard, instant power keys, smooth scroll, autostart, search-on-launch,
Ctrl+volume, island position, island style, Remote Companion toggle, dock
style (all 4), dock edge (all 4), dock space-aware, dim inactive windows,
era theme (all 11, 4.80.0), classic theme sounds (4.80.0).

Registry-only settings tested (persistence): Accent, AeroTint, Animations,
AutoMuteLock, AutoTheme, BarAero, BarCenter, BarCustom, BarOpacitySaved,
BarScheme, BarSkin, BarWeather, ClockSeconds, DndFullscreen, EcoIdle,
EyeBreak, FlashBringToTop, GameMode, GroupTasks, MenuAero, MenuCustom,
MenuMode, MenuOpacity, MenuScheme, NightLight, PreventOffscreen, SecMonMode,
SecTasks, ShiftAlt, SlideshowMinutes, StartIcon, TaskbarFlash,
TextExpander, ThemeAutoSys, VdHud, VdSlideAnim, WallGradDir, WallKind,
WallpaperFollow, WallpaperMode, Widget24, WidgetTimerMins, ClipAutoExpire,
ContentIndexCapMB, ContentIndexReconcileMinutes, SearchWatchRescanMinutes,
AbCapacity, AbChat, AbClipSync, AbConfetti, AbHttps, AbMdns, AbPinInQr,
AbUploads, AbWhitelist, AbDragFlyout, IndexServerPort, IndexServerTlsPort,
and the strings FileManager, SearchUncRoots, SearchExcludeDirs,
StartIconPath, UpdateUrl, WxPlace, WallFeed, NtpHost, IndexRemoteHost.

## Dim inactive windows default (changed in 4.79.0)

- Absent `DimWindows` value (fresh install) = **off**: no dimming, no sweep,
  Settings toggle shows off, `:dimwindows` reports OFF. Asserted by the test
  (in-memory state is poisoned to "on" first, so a wrong default cannot pass).
- Explicit `DimWindows=1` (existing opt-in) still loads as on — not
  force-migrated. Explicit `0` loads as off. Delay/opacity clamps
  (0–60000 ms, 10–100%) round-trip through save/load.

## Fixed in 4.79.0

- **Dim inactive windows was on by default** (`RegGetDword(L"DimWindows", 1)`
  and the in-memory initializer): now off by default everywhere — registry
  default, initializer, Settings hint, `:dimwindows` help/status, README,
  CHANGELOG. Existing explicit opt-ins are preserved.
- **Taskbar size was dead when the screen height was not yet known**:
  `SetBarHeight` capped the height at `g_scrH / 3`, which collapses to the
  28 px minimum while `g_scrH == 0` (early start-up / self-test), so the
  Settings stepper changed nothing. The cap now only applies once a real
  screen height is known (same fix in the bar-edge drag resize). Found by
  the settings function test's first run (34/38 rows passing; the other
  three failures were a test-helper bug — a 4-byte registry query against
  the multi-string `DockCfg` value — fixed in the test, dock settings
  themselves were persisting correctly).

## Not settings (excluded from the inventory, with reason)

- **Actions/buttons** (7 Settings rows + About tab): restart now, flush icon
  cache, flush thumbnail cache, flush both, network repair, translation
  editor, custom file-manager picker. Invoking them is destructive or opens
  UI; they hold no persisted value to round-trip.
- **User data / content**, not settings: Notes, Snippets, Fences/FenceItems,
  DockItems/DockShelf/dock profiles, WinRules, AutoTriggers, LpQueries and
  other launcher state, Recent/RecentPins, AppUsage, CalcHistory, ClipHist,
  NotifHist, McMine, DeskStacksClosed, IconPos/IconPage, CwOff/CwPos/CwSize
  (per-widget state), Zones0/ZnTplCount, Menus, DeskGroup, NoteDesks,
  AbPushSubs, AbDragAllow/AbDragDeny (per-app lists), IndexRemotes,
  ContentIndexRoots/ContentIndexExts (user lists), VdProfiles and per-desktop
  VdName/VdWallpaper/VdAccent values (per-desktop content), PageWallpaper*.
- **Credentials / secrets** (never written by a test): DavUser/DavPass/
  DavBearer, FtpUser/FtpPass, GraphTokens478/GraphClientId/GraphTenant/
  GraphScope, IndexServerToken, IndexRemoteToken, SearchPassword, AbPin,
  AbRoom, AbVapidPriv, VaultDir.
- **Internal state / bookkeeping**: Version, PreviousVersion, TourDone,
  PinsSeeded, SafeShellExtUser, BarHBeforeMetro, DimmedWindows (persisted
  dim list), VdState, NtpLastCheck/NtpOffsetMs, PrevShell/AltShell (shell
  registration record), window-size memories (CalW/CalH, LookW/LookH, NcW/NcH,
  QlW/QlH, QsW/QsH, StW/StH, WidgetW), IslandMon/DockMon0 (monitor choice is
  re-derived from the device name), DeskPage, LpEdit/LpLayout/LpQueryPin,
  AutoThemeSunrise/AutoThemeSunset (computed), AbAccent/AbTheme (hub look is
  driven from the AirBridge page, persisted values only), AbAutostart/
  AbAutostartWin (service/autostart registration — see untestable).
- **Dynamic per-item keys** (suffix = monitor/desktop/dock index):
  MonAccent<i>, MonBar<i>, VdAccent<i>, VdHideIcons<i>, VdWall*<i>,
  DockItems<i>, DockMon<i>, DockProf<i>_<s>, LpLinks|<name>, RecentByApp
  subkey. Their base settings are covered above; the per-item values are
  content/state.

## Untestable under Wine (explicit list — not claimed tested)

- **Auto-allow location** (Settings → Desktop): turning it on writes
  system-wide location-consent registry keys (HKCU + HKLM policy) that cannot
  be restored exactly; the toggle is inventoried but never driven by the
  test. Its persisted `AutoAllowLocation` value is covered by the snapshot.
- **Live servers**: Remote Companion (:8973), AirBridge room/HTTPS/mDNS,
  central index server + TLS, index remotes, Graph/SharePoint, FTP/WebDAV
  search, update check download. Only their persisted toggles/ports/URLs are
  round-tripped; bind/serve/TLS behaviour needs real network peers.
- **Shell registration**: becoming the Windows shell (Winlogon Shell value),
  autostart's actual logon launch (the Run value itself is round-tripped),
  AirBridge Windows-service install, safe-shell-extensions' next-start DLL
  filtering, icon-overlay handlers' next-start effect.
- **Hardware / OS services**: DDC/CI monitor control, Ctrl+volume effect,
  power plans, GameMode fullscreen detection, EcoIdle, NightLight,
  AutoMuteLock, location sensors, SMTC media session behind Dynamic Island,
  Flip3D rendering, smooth-scroll hook effect, instant-power hotkey grab.
  Their persisted values round-trip; the effects need real Windows/hardware.
- **Content-index / search services**: ContentIndexOn and friends start a
  background indexer over real drives; only cap/reconcile/rescan values are
  round-tripped here (indexer behaviour has its own self-tests).

## Results

Wine `--self-test` (Xvfb, 1280x800) for 4.82.0: **672 ok / 4 FAIL**
(4.81.0 baseline 588/4; +84 checks). Failures: Start-menu index 0
programs under Wine, Quick Uninstaller 0 apps, power plans/TCP 0 under
Wine (all pre-existing), plus IsFullscreenApp detection this run
(`IconForPathFast` timing passed this run — the 4th slot flaps between
Wine-environment checks). Settings: inventoried 170, Settings window
40/40, hotkeys 45/45, registry settings 84/84, dim-default 4/4,
restored exactly — 169/170 tested, auto-allow-location
still inventoried-not-driven (above). Baselines: 4.80.0 491 ok / 4 FAIL —
no new failures; 97 new 4.81 checks account for the increase.
