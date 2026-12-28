<p align="center">
  <img src="assets/StarDesktop-512.png" width="144" alt="StarDesktop icon">
</p>

<h1 align="center">StarDesktop</h1>

<p align="center">
  <strong>A fast, zero-dependency replacement Windows shell written in pure C++ (Win32 + GDI+).</strong><br>
  Real shell desktop icons, customizable taskbars, 7 Start menu styles, native NTFS MFT instant search, Launchpad, Mission Control, Dynamic Island, floating glass widgets, and built-in system utilities — all in a single executable.
</p>

![StarDesktop UltraSearch & UltraFind](screenshots/stardesktop-4.77.0.png)

<p align="center">
  <a href="https://github.com/testednation/StarDesktop/releases/tag/v4.86.1"><img src="https://img.shields.io/badge/release-v4.86.1-blue?style=flat-square" alt="Release v4.86.1"></a>
  <img src="https://img.shields.io/badge/platform-Windows%20XP%20SP3%20%E2%80%93%2011%20(x64%20%26%20x86)-0078D6?style=flat-square" alt="Windows XP SP3 to 11">
  <img src="https://img.shields.io/badge/stack-C%2B%2B%20%7C%20Win32%20%7C%20GDI%2B-informational?style=flat-square" alt="C++ Win32 GDI+">
  <img src="https://img.shields.io/badge/dependencies-Zero%20external%20DLLs-brightgreen?style=flat-square" alt="Zero DLLs">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-green?style=flat-square" alt="MIT License"></a>
</p>

![StarDesktop UltraSearch](screenshots/stardesktop-4.77.0.png)

<p align="center"><em>StarDesktop 4.77.0 UltraSearch (captured under Wine).</em></p>

![StarDesktop taskbar drag and drop](screenshots/stardesktop-4.79.0.png)

<p align="center"><em>StarDesktop 4.79.0 taskbar pin insertion marker + already-pinned flash (simulated drag state, captured under Wine).</em></p>

![Era themes](screenshots/theme-win95.png)
![Era themes](screenshots/theme-xp-blue.png)
![Era themes](screenshots/theme-macos-dark.png)

<p align="center"><em>StarDesktop 4.80.0 era themes: Windows 95 classic, XP Luna Blue, macOS Dark menu bar (simulated bar state, captured under Wine; era fonts/icons substituted by Wine).</em></p>

![macOS menu bar](screenshots/mac-menu.png)
![macOS Genie](screenshots/mac-genie.png)
![macOS Spotlight](screenshots/mac-spotlight.png)

<p align="center"><em>StarDesktop 4.82.0 macOS theme: functional menu bar with open File menu, Genie minimize mid-warp, Spotlight pill (simulated state via `--shot`, captured under Wine; invented data, Wine-substituted fonts/icons).</em></p>

![Tesla Open Deck Dark](screenshots/tesla-open-deck-dark.png)
![Tesla Open Deck Light](screenshots/tesla-open-deck-light.png)

<p align="center"><em>StarDesktop 4.84.0 Tesla Open Deck desktop dashboard style — Night (Dark) and Day (Light) EV cockpit modes with live telemetry, media, open-deck action pads, app deck, and floating Tesla dock (pure Win32 + GDI+ procedural vectors, captured under Wine).</em></p>

![Windows 11 Mica Fluent Start Menu](screenshots/v486-win11-start.png)
![Windows XP Luna Blue](screenshots/v486-xp-luna.png)
![Windows 7 Aero Glass](screenshots/v486-win7-aero.png)
![Windows 8 Metro](screenshots/v486-win8-metro.png)
![Muelle Liquid-Glass Dock](screenshots/v486-muelle-dock.png)

<p align="center"><em>StarDesktop 4.86.1: Zero-tofu vector glyphs across Windows 11 Mica Fluent, Windows XP Luna, Windows 7 Aero Glass, Windows 8 Metro, and the Muelle Liquid-Glass Dock with 8 Live Cards, AI Usage Monitor, pixel-art Mascot Companion, and 50 Collectible Travel Postcards (captured under Wine 9.0).</em></p>

---

## Download (`v4.86.1`)

Grab the latest zero-dependency release binaries (`StarDesktop.exe` x64, `StarDesktop32.exe` x86, `StarDesktopXP.exe` XP SP3, portable ZIPs, and `SHA256SUMS.txt`) from [GitHub Releases](https://github.com/testednation/StarDesktop/releases/tag/v4.86.1) or [GitLab Releases](https://gitlab.com/ibay770/stardesktop/-/releases):

> **Try safely first:** Run `StarDesktop.exe` as a normal app before setting it as your default Windows shell. Press **`Ctrl+Alt+Shift+R`** at any time to immediately restore Windows Explorer and exit StarDesktop, or **`Ctrl+Alt+R`** to restart StarDesktop.

---

## Highlights

- **Zero-Tofu Vector Glyphs, Authentic XP/7/8/11 Desktop Polish & Muelle Liquid-Glass Dock (`4.86.0` / `4.86.1`):**
  - **Zero missing-glyph squares (`feat_v486_ui_polish.h`):** Pure GDI+ vector glyph renderer replaces every `Segoe MDL2 Assets` icon, geometric symbol, and emoji across Start Menus, Taskbars, Quick Settings, Calendar, Settings, Dock, and Tutorial — eliminating tofu boxes on Windows XP, 7, 8, 10, 11, and Wine (including fixing `"All apps"` and `"Live"` strings).
  - **Authentic Windows XP, 7, 8 & 11 polish:** Fixed the Windows 11 Start Menu giant-oval bug and footer user-avatar alignment, implemented centered floating rounded Mica Fluent cards + working scrollable **All apps ▸ / ◂ Back** view; upgraded **Windows XP Luna (Blue/Olive/Silver)** with glossy rounded-top header, orange divider, pure white left column, green circular **All Programs ▸**, amber/red Log Off & Turn Off buttons, rounded green **"start"** taskbar pill, and recessed cyan tray well; upgraded **Windows 7 Aero Glass** with dark crystal glass reflections, pure white rounded inner programs pane, sky-blue hover pills, and glowing sapphire Aero Start orb; added **Windows 8 - Metro** era theme + wide Live Clock/Date & System tiles.
  - **Muelle Liquid-Glass Dock (`feat_v486_muelle.h`, `:muelle` / `muelle-dark` / `muelle-light`):** Translucent Liquid-Glass floating dock (bottom/left/right edge) with smooth non-overlapping Gaussian hover magnification, click-active-to-minimize, Downloads Stack, Recycle Bin drag-and-drop recycling, all **8 Live Dock Cards** (AI Usage monitor for Claude Code / Codex / Gemini CLI / Antigravity / OpenCode, System Monitor, System Status, File Shelf, Clock, Weather, Media equalizer, Your Phrases), **6 reactive pixel-art Dock Mascot Companions** (Crab, Cat, Fox, Capybara, Santa, Mochi), and **50 Collectible Travel Postcards**.
- **Typing-Safe Keyboard Hook + Grab & Move + PowerToys Suite (`4.85.0`):**
  - **Fixed keys activating flyouts & StarDesktop when typing:** Self-healing physical modifier tracking (`WinKeyTapState::SyncPhysical` + `HkModifierState` on every keypress, 100 ms tick, and `WM_WTSSESSION_CHANGE` lock/unlock) eliminates stuck `Win`/`Ctrl`/`Alt`/switcher/key-capture states; strict Left-Alt-only exclusion prevents AltGr international typing from firing `Ctrl+Alt+*` or `Alt+Space`; non-blocking `GetGUIThreadInfo` typing guards stop `Ctrl+Left/Right`, `Ctrl+Shift+T/R`, `F1/F2`, and Double-Esc from hijacking text boxes, icon renames, browsers, and editors.
  - **Grab & Move + Grab & Resize (`Left Alt + Left-Drag` / `Right-Drag` anywhere, `:grabmove`):** Move any window from anywhere inside its body (auto-unmaximizes cleanly, snaps into FancyZones with `Shift`), or Right-Drag to resize from the nearest 3×3 edge/corner quadrant.
  - **Zero-Dependency PowerToys Suite (`:powertoys` / `:pt`):** **Find My Mouse** (lone double Left-Ctrl spotlight), **Mouse Click Highlighter** (`:highlighter`), **Mouse Pointer Crosshairs** (`Win+Alt+P`), **Mouse Jump** (`Win+Shift+J`), **Screen Ruler** (`Win+Alt+M` — Bounds, Spacing pixel-edge scanner, Horizontal, Vertical), **Always On Top Colored Border Ring** (`Win+Ctrl+T`), **Crop and Lock** (`Win+Ctrl+Shift+T` live cropped mini-window), **Advanced Paste Palette** (`Win+Ctrl+Alt+V` plain / `Win+Shift+Alt+V` palette), **Quick Accent Picker** (`Win+Alt+A`), **Image Resizer** (`:imgresize`), and **Peek** (`Ctrl+Space` on desktop).
- **Tesla Open Deck Desktop Dashboard Style (`4.84.0`):** Set a clean-room EV cockpit + customizable open-deck workspace directly as your desktop style (`Right-click Desktop → Desktop style → Tesla Open Deck Dashboard`, `Personalize → Era theme → Tesla Open Deck (Dark / Light)`, `Settings → Desktop → Tesla Open Deck dashboard`, or launcher `:tesla` / `:opendeck` / `:theme tesla-deck`). Features a left telemetry cockpit (clock/date, battery/AC EV gauge, Day/Night toggle, PRND-style virtual-desktop Space selector, live EV power bar, speedometer-style CPU/RAM readout beside a procedural top-down EV silhouette & Autopilot lane graphic, live CPU/RAM dual sparklines, clickable storage drive bars, and 6 quick controls), a right Open Deck workspace (Spotlight search pill, Overview / Apps / Controls tabs, Now Playing media card, Weather/Environment card, 8 tactile Open Deck action pads, paginated App Deck grid, and tactile Volume/Brightness controls), and a bottom floating Tesla Dock bar — 100% pure Win32 + GDI+ procedural vectors with zero external DLLs or font dependencies.
- **Crash, Hang, Flicker Hardening & Windows XP SP3 Edition (`4.82.1`):** Fixed the startup `0xC0000005` crash loop (`g_taskCs` entered by `BarRender`/`SecRender` before deferred `RegisterTaskbarListCOM()` — replaced with static `SRWLOCK g_taskLock`), fixed 17 racy/uninitialized lazy `CRITICAL_SECTION`s via 3-state `EnsureCsOnce`, resolved an AirBridge AB-BA deadlock and WebSocket TLS UAF, fixed external-restore Genie iterator invalidation & integrity-level buffer sizing, fixed `SnipPaint` out-of-bounds vector access and GDI+ shutdown guards, removed 30-second UI-thread hang vectors (`IsHungAppWindow`, `ShowWindowAsync`, `SWP_ASYNCWINDOWPOS`, async `LocationAllowAll`), eliminated 20+ flicker/flash sources (chevron hover loop, floating widget present-skip, Quick Settings `WM_APP_BRIGHT` churn, Spotlight `WS_CLIPCHILDREN`, pre-paint before `UpdateLayeredWindow`/`AnimShow`, Launchpad & Space HUD animation flashes, Aero Peek vs Dim-inactive fight, Dock/SecBar/Loupe/Prompt/PinImg flicker), and added a dedicated **Windows XP SP3 32-bit edition** (`StarDesktopXP.exe`, PE32 subsystem `5.01`, dynamic XP shims in `xp-compat.h` with zero static Vista+ DLL/API imports) alongside the standalone x86 portable build.
- **Hard Leftovers (`4.82`):** CAB Quantum archives decode in search + content index (verified byte-exact against cabextract fixtures); central index replication (`:indexserver repl`, off by default, replication-scoped tokens, snapshot/delta + tombstones); JBIG2 PDF images decode (arithmetic symbol/text + generic/MMR subset, feeds OCR; Huffman/refinement/halftone unsupported and counted); external restores reverse-Genie from the Dock; `--shot` simulated screenshots; SASLprep NFKC for AES-256 PDF passwords. Still not shipped, honestly: 7z PPMd (two clean-room attempts not byte-exact vs 7z fixtures), JPX (third-party WIC codec only), compressed RAR (proprietary), PDF R7/AES-GCM.
- **Partial Rows Closed (`4.81`):** macOS menu bar menus actually work (star/app/File/Edit/View/Window/Help), Genie minimize warps a snapshot into the Dock, Spotlight pill search in mac themes; PDF CCITT/DCT image streams decode and OCR via Windows OCR when available; cab/7z/rar entries extract into the content index with a USN journal tail on NTFS; central index gains per-user tokens (`:indexserver users`, /admin); Graph sign-in via browser PKCE (`:graphsearch auth browser`); AirBridge extension pairings survive restarts and `:airbridge service refresh` applies settings live. Honest limits in `docs/search-parity.md` / `docs/airbridge.md`.

- **RetroBar + macOS Era Themes (`4.80`):** `:theme win95`, `:theme xp-blue`, `:theme win7`, `:theme macos-dark`... One switch changes layout, bar height/position, font, icon labels, accent and wallpaper together - classic bevelled Start button and opaque labels, Luna orb, Vista/7 Aero glass, or a macOS top menu bar (star glyph, app name, menus, traffic lights) with a magnifying bottom Dock. `:theme default` restores your exact previous layout; per-theme accent, classic sounds toggle, and text-file import/export included. StarDesktop surfaces only - other apps' windows are not rethemed.

- **Taskbar Drag & Drop, Complete (`4.79`):** Drag files/folders from Explorer (or a desktop icon, or the Drop Shelf) onto **any** taskbar — main or secondary-monitor. Drop on a program to open with it, on a folder to copy into it, on a menu button to add menu items, or on empty space / between buttons to **pin at that exact position** (accent insertion marker while you drag; multi-file drops keep their order and skip duplicates). An already-pinned file flashes its existing button instead of silently doing nothing. Auto-hide bars reveal from their edge strip and stay up while you drag over them; long paths (>260 chars) and Shell IDList items that resolve to a real path work; Start/tray/clock/show-desktop are no-drop controls.

- **Single Executable, Zero Runtime & Instant Logon (`4.74`):** Pure Win32 + GDI+ with no .NET, Electron, WebView2, or third-party DLLs. Signals Windows `ShellDesktopSwitchEvent` / `ShellReadyEvent`, satisfies `userinit.exe`'s `WaitForInputIdle()` in `< 1 ms`, uses non-blocking work-area broadcasts, and defers heavy I/O/COM startup so the desktop appears immediately on logon with zero 30-second delay. Settings live in `HKCU\Software\StarDesktop`; logs and caches in `%LOCALAPPDATA%\StarDesktop`.
- **Crisp Per-Monitor DPI Typography & Instant Clean Desktop (`4.73`):**
  - Spacious non-overlapping layouts across Desktop Icons (DPI-scaled cells with clean icon-to-label separation), Settings (`48 px` rows, `32 px` header search bar, separated label/hint lines), Quick Settings (`464 px` tiles, media, Wi-Fi & power rows), Notification Center (`80 px` rows + fixed row hit-testing), Calendar (measured `HH:MM` + `:ss` clock & split footer), Appearance flyout, Tray Overflow, and Start Menu results.
  - Press **`Shift+R`** on the desktop (or **`Win+Shift+H`** globally / `:icons`) to hide or restore all desktop icons, fences, and stack headers cleanly with persistence across restarts.
- **macOS-Style Smooth Virtual Desktops / Spaces (`4.72`):**
  - **60 FPS Horizontal Slide Transition & Floating Glass Space HUD (`Win+Ctrl+Left/Right/1..9`, `Win+Ctrl+D`, `Win+Ctrl+F4`, `:space`):** Freezes the outgoing Space before swapping underneath for zero flicker, glides smoothly with a 24 px dark gutter and cubic ease-out deceleration, displays a translucent floating glass Space Indicator Pill HUD, and supports 260 ms debounced horizontal wheel/trackpad gestures.
  - **Full Per-Space Isolation:** Every Space keeps its own independent wallpaper (image + fit mode, solid colour, 2-colour gradient, or procedural Live Wallpaper), accent colour, floating glass widgets (`desk=<n|all>`), docked Widget Panel toggle, Sticky Notes, desktop icon visibility (clean minimalist Spaces), desktop page, owned popup/dialog tracking, and Space-Aware ExtraDock refresh.
- **Next Parity Slice (`4.78`):** PDF AES-256 R5/R6 + LZW + Type3, BZip2/CAB-LZX/7z BCJ/BCJ2/AES archive grep, live-watcher content index with stemming/prefix/fuzzy, central-index TLS/full-text/multi-host, `:graphsearch` Graph device-code + DASL; AirBridge PWA + Web Push, drag-v2, SAN cert + mDNS, optional Windows service, MV3 Chrome extension. Honest matrices: [`docs/search-parity.md`](docs/search-parity.md), [`docs/airbridge.md`](docs/airbridge.md).
- **Next Parity Slice (`4.77`):** PDF object streams + RC4/AES-128 decryption, legacy .doc/.xls/.ppt content search, CAB/7z/RAR/TAR/GZ/XZ archive grep, `:ftpsearch` FTP/FTPS + `:davsearch` WebDAV/SharePoint search merging into UltraSearch, PDF export, opt-in `:contentindex` full-text index, `:indexserver` central LAN index; AirBridge WebSocket realtime, drag-start flyout, hub customization + Ctrl+K palette, opt-in autostart + HTTPS. Honest matrices: [`docs/search-parity.md`](docs/search-parity.md), [`docs/airbridge.md`](docs/airbridge.md).
- **Live Walk-Volume Tail, Streaming Containers, PDF ToUnicode & Bulk Ops (`4.76`):** FAT/exFAT/network/UNC roots update live via `ReadDirectoryChangesW` (overflow = targeted rescan, notification-less shares = periodic rescan); content search streams containers/entries of any size (no 64/32/512 MB caps, zip-bomb guards only); PDF subset fonts decode through `/ToUnicode` CMaps; Ctrl/Shift/Ctrl+A multi-select with bulk copy/move/rename-pattern/recycle, progress/cancel, collision prompt and undo; saved searches, `not:<text>` negative content search, RTF/XLSX export.
- **AirBridge room (4.76.0)** — `:airbridge on` turns StarDrop into a PIN-protected LAN room: browser vault with folder upload/previews/bulk ZIP, clipboard sync, peer chat/ping, QR pairing, and a drag-and-drop flyout (drop on a peer or the room vault). Clean-room from [ursishant/airbridge](https://github.com/ursishant/airbridge) (Apache-2.0) feature list; see `docs/airbridge.md` for the honest parity matrix and threat model.
- **In-place upgrade installer (4.76.0)** — installing over an existing StarDesktop auto-overwrites it (settings preserved, silent installs too), force-closes a running shell/watchdog if needed, and relaunches the new version when it was running or is the registered shell.
- **All-Drives Search, UltraSearch/UltraFind Parity & Dim Inactive Windows (`4.75`):**
  - **Every file on every drive, no startup lag:** fixed + removable + mapped network (+ opt-in UNC via `:searchroots`) volumes are indexed automatically with hot-plug handling; NTFS via MFT, everything else via a whole-root parallel walk with no skip-list/caps (exclusions opt-in via `:searchexclude`). The `SDMFT3` cache publishes instantly and reconciles with present drives while per-volume workers rescan in the background; searches use a shared lock with unlocked stat/grep and honest result totals.
  - **UltraSearch & UltraFind (`:ultrasearch` / `:us`, `:ultrafind` / `:uf`):** boolean `AND`/`OR`/`NOT`, whole-word/case toggles, `size:`/`dm:`/`ext:`/`drive:`/`attr:`/`dup:` filters, drive multi-select, content search inside ZIP/Office/PDF (PDF partial), duplicate finder, highlighted snippets, CSV/TSV/HTML/JSON export, search history. Honest parity matrix: [`docs/search-parity.md`](docs/search-parity.md).
  - **Dim inactive windows (`:dimwindows`):** off by default (an existing explicit `DimWindows=1` stays on). When enabled with `:dimwindows on` or Settings, non-active windows fade to 75% opacity (configurable delay/opacity), restore instantly on activation and fully on exit.
- **Zero-Freeze NTFS MFT Search, Persistent Disk Cache & UltraSearch / UltraFind (`4.61–4.71`):**
  - Reads the NTFS Master File Table directly (`FSCTL_ENUM_USN_DATA`), streams `mft.cache` to disk completely outside `g_mftCs` (~30 ms cold-boot restore + live `FSCTL_READ_USN_JOURNAL` catch-up + O(1) move volume publish), and uses a **64-bit char+bigram bloom pre-filter**, **bounded top-K zero-allocation scanning**, **cooperative keystroke cancellation**, **zero UI-thread disk/shell icon I/O** (`IconWorkerThread`), and **Prefix Frecency Memory**.
  - **Async UltraSearch & UltraFind (`:ultrasearch` / `:us`, `:ultrafind` / `:uf`):** Non-blocking background multi-column NTFS MFT & full-file content grep window with clickable filter chips (`All`, `Docs`, `Images`, `Video`, `Audio`, `Code`, `Archives`, `Apps`, `Folders`, `>50MB`, `Today`), Regex (`std::wregex`), UTF-8/UTF-16LE line-number + match-snippet preview, sortable columns, right-click actions, and one-click CSV export.
  - **Built-In Performance Profiler HUD (`:perf`), Idle Power-Saver (`:eco`) & EcoQoS (`:proclimit`):** Live search/paint/RAM/handle HUD with one-click RAM compaction, reusable desktop back-buffers, idle timer throttling, and Windows 11 EcoQoS process efficiency mode.
- **Powerful Search & Launcher (`Alt+Space` / `Win+S` / `Win+Q`):**
  - Scoped instant prefixes: `f <q>` (folders), `d <q>` (user docs/downloads), `p <q>` (running processes + EcoQoS), `s <q>` (Windows & StarDesktop Settings), `b <q>` (browser bookmarks).
  - Operators: `ext:pdf;docx`, `folder:` / `dir:`, `file:`, `path:docs`, `!exclude`, `size:>100mb`, `size:<1gb`, `dm:today|yesterday|thisweek|thismonth|thisyear|YYYY-MM-DD`, `in:<text>` (file content grep), wildcards (`*`, `?`), and typo-tolerant fuzzy matching (`chrmoe` → `chrome.exe`, `ntpd` → `notepad.exe`).
  - Built-in calculator with history, unit/currency converter, color preview, Command Prompt (`>`) & PowerShell (`>>`) runner, browser bookmarks (`b <query>`), clipboard history, notes, process killer, window switcher, right-click file actions (SHA-256, ZIP, Terminal, GDI+ image convert), and colon commands (`:repair`, `:sysrepair`, `:clean`, `:startupmgr`, `:audio`, `:ports`, `:awake`, `:pick`, `:pinclip`, `:ocr`, `:dns`, `:firewall`, `:privacy`, `:proxy`, `:hosts`, `:workspace`, `:power`, `:gamemode`, `:location`, `:hash`, `:imgconv`, `:diag`, `:usb`, `:screentime`, `:mic`, `:uninstall`, `:gallery`, `:backup`, `:restore`).
- **7 Start Menu Layouts (`Win+Shift+U`):** Classic, Metro Live Tiles, Windows 7 (OpenShell style), Windows XP, Windows Vista, Windows 11 centered card, and Windows 10 Live Tiles — switchable in place without reopening.
- **Customizable Multi-Monitor Taskbars & ExtraDock:** Dock to any screen edge, real Acrylic blur-behind (`SetWindowCompositionAttribute`), grouped window buttons with grid hover previews, custom nested taskbar menus & live folder menus, jump lists, per-monitor themes/accents, notification center (`Win+N`), quick settings (`Win+A`), and resizable flyouts.
- **Desktop, Fences, Launchpad & Mission Control:** Real shell desktop icons with Quick Look (`Space`), 4-page Desktop Fences with per-page wallpapers, Launchpad app grid (`Win+Shift+B`), Mission Control (`Win+Shift+W`), custom Snap Zones (`Win+Z`), and per-app/per-window rules (`Win+Shift+R`).
- **Dynamic Island / Taskbar Notch & Interactive Glass Desktop Widgets 2.0 (`Win+W` or Drag on Desktop):** Drag on blank desktop space (primary or secondary monitor) or `Alt+drag` anywhere to draw a widget box and pick from 8 widgets in Standard Dark Glass, Liquid Glass, Candy Glass, or Solid styles with Always-on-Top (`topmost=1`), live standalone SMTC/Weather feeds, live scrolling **Sparkline Graph** widgets (`%cpugraph%`, `%netgraph%`, `cpugraph.ini`), **Interactive Clickable Desktop Checklist** (`action=checklist`, `checklist.ini`), **TCP Port Monitor** (`%port:host:port%`), `:gallery` pack, and live tokens.
- **StarDrop Radar, LocalSend v2 & LAN QR Web Drop (`:drop`, `:radar`, `:share`, `:relay`):** AirDrop/NekoDrop-style pulsing GDI+ peer radar with native **LocalSend v2** LAN discovery & streaming transfer (`224.0.0.167:53317` + `:53317`), **`Ctrl+V` paste-to-send** (files/screenshots/text), instant **LAN QR File Share & Phone Browser Drop** (`:8974`, zero phone app needed), and **Cross-Protocol Auto-Relay** rules.
- **System, Developer, Privacy, Network, Display & Productivity Suite (`4.63–4.70`):**
  - **Audio, Visual & Presentation (`:mixer`, `:livewall`, `:draw`, `:zoom`):** Floating Core Audio per-app volume mixer, procedural GDI+ live wallpapers (Starfield, Matrix Rain, Aurora, Bokeh — auto-pauses on battery/fullscreen), full-screen Screen Draw annotation pen with PNG save, and `2×–8×` freezeable Cursor Magnifier loupe.
  - **Drop Shelf, Batch Rename, Diff & Smart Clipboard (`:shelf`, `:rename`, `:diff`, `:clipguard`):** Yoink-style floating File Drop Shelf with real OLE drag-out, Batch File Renamer with preview & undo, LCS color-coded Diff Viewer, and 30 s auto-wipe Clipboard Guard for API keys/cards.
  - **Macros, Auto-Triggers, Scratchpad & Timeline (`:macro`, `:trigger`, `:pad`, `:timeline`):** Chained workflow macros, AC/battery/monitor/clock auto-triggers, 4-tab auto-saving Markdown Scratchpad (`Ctrl+T` checkboxes), and 24-hour Activity Timeline with CSV export.
  - **System Internals & Security (`:events`, `:schtasks`, `:shred`, `:prune`, `:tweaks`, `:portcheck`):** Event Log & BSOD Minidump reader (`wevtapi.dll`), Scheduled Tasks manager, 3-pass file shredder, empty-folder pruner, instant Windows tweaks (extensions, hidden files, independent dark modes, mouse acceleration, God Mode), and TCP port connect checker.
  - **Developer & Power-User Toolkit (`:b64`, `:url`, `:json`, `:case`, `:qr`, `:env`, `:services`, `:top`, `:trimmem`):** Base64/URL/JSON/case transformers, pure C++ offline ISO/IEC 18004 QR code card generator, User/System env var & broken `PATH` cleaner, Windows Services start/stop manager, and live RAM top & working-set trimmer.
  - **Display & Ergonomics (`:monitor`, `:mon`, `:dim`, `:spotlight`, `:eyebreak`):** External desktop monitor DDC/CI hardware brightness & VCP input switcher (wired into Quick Settings brightness slider fallback), multi-monitor cursor teleport/lock, click-through screen dimmer & Focus Spotlight behind the active window, and 20-20-20 eye-break reminders.
  - **Clipboard, Timers & Automation (`:plain`, `:expand`, `:timer`, `:tz`, `:automute`, `Win+V`):** Plain-text paste, global abbreviation text expander (`;date`, `;time`, `;dt`, `;shrug` + custom rules), named countdown timers, 23-city World Clock, auto-mute on screen lock (`WTS_SESSION_LOCK`), and password-manager-aware clipboard history.
  - **Storage & Desktop Intelligence (`:disk`, `:dupes`, `:whoislocking`, `:organize`):** Largest-files disk scanner, exact size + SHA-256 duplicate finder, Restart Manager file lock inspector (also on launcher right-click), and one-click Desktop Fence Auto-Organizer with undo.
  - **System Repair, Network, Hardware & Location (`:repair`, `:sysrepair`, `:clean`, `:startupmgr`, `:audio`, `:ports`, `:dns`, `:firewall`, `:privacy`, `:proxy`, `:hosts`, `:lan`, `:wol`, `:ping`, `:hw`, `:wifipass`, `:location`):** Non-blocking Internet Repair, DISM/SFC health repair, disk cleaner, startup manager, audio & DNS & power plan switchers, TCP port inspector, LAN ARP scanner + Wake-on-LAN, ICMP ping monitor, hardware report, Wi-Fi password reveal + scannable Wi-Fi QR, Privacy Dashboard with live cam/mic Dynamic Island dot, and auto-allow Windows location.
  - **Screen Tools & Workspaces (`:awake`, `:pick`, `:pinclip`, `:ocr`, `:workspace`, `:power`, `:gamemode`):** Keep-Awake timer, 11×11 zoomed Color Picker & pixel ruler, always-on-top Pin Clipboard Image, drag-select WinRT OCR text grab, multi-monitor window layout workspaces, and auto Game Mode.

---

## Launcher Syntax

| You type | What you get |
| --- | --- |
| `<name>` | Apps, files, and folders via native NTFS MFT (`ext:pdf;docx`, `folder:`, `file:`, `path:docs`, `!tmp`, `size:>100mb`, `dm:today`, `in:todo`, `report*2026*.pdf`) with fuzzy fallback |
| `b <query>` / `:bookmarks` | Search local BrowserOS, Chrome, Edge, Brave & Vivaldi bookmarks |
| `f <q>`, `d <q>`, `p <q>`, `s <q>` | Scoped search: folders only, user docs/downloads, running processes (EcoQoS), Windows/StarDesktop Settings |
| `:ultrasearch` / `:us`, `:ultrafind` / `:uf` | All-drives visual search (boolean, chips, regex, content in ZIP/Office/PDF, duplicates, CSV/TSV/HTML/JSON export) & content grep with highlighted snippets |
| `:dimwindows` | Dim inactive windows to 75% opacity, off by default (`on`/`off`/`3s`/`60%`) |
| `:searchroots`, `:searchexclude` | Extra UNC search roots; opt-in search exclusions (default: index everything) |
| `:perf`, `:eco`, `:proclimit` | Live Performance Profiler HUD (search ms, paint µs, RAM, compact), Idle Power-Saver, Windows 11 EcoQoS throttler |
| `> dir` / `>> Get-Process` | Run in Command Prompt or PowerShell, or preview hidden output |
| `= 2+2*3`, `20% of 150`, `sqrt(2)` | Calculator with history (`=` lists history, `ans` is last result) |
| `5 km to mi`, `100 usd to eur` | Unit and currency conversion |
| `#ff8800`, `rgb(255,136,0)` | Color preview in hex, RGB, and HSL |
| `? <query>` | Web search |
| `clip`, `note <text>`, `kill <name>`, `w <title>` | Clipboard history, sticky notes, end process, switch window |
| `:diag`, `:mft`, `:reindex`, `:frequent` | Live diagnostics & hotkey conflict report, MFT index stats, reindex, top opened files |
| `:b64`, `:url`, `:json`, `:case`, `:qr` | Base64/URL/JSON/case transforms & offline scannable QR code card |
| `:env`, `:services`, `:top`, `:trimmem` | Env vars & broken PATH cleaner, Windows Services start/stop, RAM top & working-set trim |
| `:monitor`, `:mon`, `:dim`, `:spotlight`, `:eyebreak` | External monitor DDC/CI brightness/input, cursor teleport/lock, dimmer/spotlight, 20-20-20 reminder |
| `:plain`, `:expand`, `:timer`, `:tz`, `:automute` | Plain-text paste, global text expander, countdown timers, world clock, auto-mute on lock |
| `:disk`, `:dupes`, `:whoislocking`, `:organize` | Largest files scanner, SHA-256 duplicate finder, file lock inspector, Desktop Fence organizer |
| `:lan`, `:wol`, `:ping`, `:hw`, `:wifipass` | LAN ARP devices, Wake-on-LAN, ICMP ping latency, hardware report, Wi-Fi password & QR |
| `:drop`, `:share`, `:relay`, `:portcheck` | StarDrop LocalSend v2 Radar, LAN QR file share/web drop, auto-relay rules, TCP port check |
| `:mixer`, `:livewall`, `:draw`, `:zoom` | Per-App Volume Mixer, procedural live wallpapers, screen draw pen, `2×–8×` cursor loupe |
| `:shelf`, `:rename`, `:diff`, `:clipguard` | File Drop Shelf (OLE drag-out), batch renamer + undo, LCS diff viewer, 30 s clipboard guard |
| `:macro`, `:trigger`, `:pad`, `:timeline` | Workflow macro chains, context auto-triggers, 4-tab scratchpad, 24-hour activity timeline |
| `:events`, `:schtasks`, `:shred`, `:prune`, `:tweaks` | Crash/Event Log reader, Scheduled Tasks, 3-pass file shredder, empty-folder pruner, Windows tweaks |
| `:repair`, `:dns`, `:firewall`, `:proxy`, `:hosts` | Internet repair, DNS switcher, per-app firewall blocker, system proxy toggle, hosts file viewer |
| `:sysrepair`, `:clean`, `:startupmgr`, `:audio`, `:ports` | DISM/SFC health repair, temp/cache disk cleaner, startup manager, audio output switch, TCP port inspector |
| `:awake`, `:pick`, `:pinclip`, `:ocr` | Keep-Awake timer, screen color picker & pixel ruler, pin clipboard image on top, WinRT OCR text grab |
| `:workspace`, `:power`, `:gamemode`, `:privacy`, `:location` | Window layout workspaces, power plan switcher, auto Game Mode, privacy dashboard, auto-allow location |
| `:hash`, `:imgconv`, `:usb`, `:screentime`, `:mic`, `:uninstall` | SHA-256 checksum, GDI+ image convert, USB safe-eject, screen time, mic mute, quick uninstaller |
| `:gallery`, `:widget`, `:widgets`, `:notch`, `:remote` | Install gallery widgets, open widget picker, toggle panel/notch, open Wi-Fi Remote Deck (`:8973`) |
| `:space [1-9\|new\|close\|rename\|icons\|widgets\|anim\|hud]` | Switch, add, close, rename, or customize macOS-style Virtual Desktops (Spaces) |
| `:icons` / `:hideicons` | Toggle hiding or showing all desktop icons, fences, and stacks (also `Shift+R` on desktop / `Win+Shift+H`) |
| `:backup`, `:restore`, `:export`, `:import` | Full `HKCU\Software\StarDesktop` backup/restore or portable layout export/import |
| `:powertoys`, `:grabmove`, `:findmouse`, `:highlighter`, `:crosshair`, `:mousejump` | PowerToys hub, Alt+Drag Grab & Move/Resize, Find My Mouse, Click Highlighter, Crosshairs, Mouse Jump |
| `:ruler`, `:croplock`, `:advpaste`, `:accent`, `:imgresize`, `:aotborder`, `:peek` | Screen Ruler, Crop & Lock live window, Advanced Paste, Quick Accent, Image Resizer, AOT border, Peek |
| `:hotkey`, `:lang`, `:tutorial`, `:shellsettings` | Rebind shortcuts, switch language (EN/ZH), open 5-tab interactive walkthrough, open Settings |

In the result list: **Enter** opens, **Ctrl+Enter** runs as administrator, **Shift+Enter** opens containing folder, **Alt+Enter** shows properties, **F3** toggles preview pane, **Ctrl+Space** opens Quick Look, **Ctrl+D** pins to desktop, **Ctrl+P** pins to taskbar.

---

## Key Shortcuts

| Keys | Action |
| --- | --- |
| `Win` | Toggle Start menu (tap again to close) |
| `Alt+Space`, `Win+S`, `Win+Q` | Spotlight-style launcher (Left Alt only; AltGr never triggers) |
| `Left Alt + Left-Drag` / `Right-Drag` | **Grab & Move** any window from anywhere (+`Shift` snaps to FancyZones) / **Grab & Resize** from nearest edge/corner |
| `Left Ctrl` twice (alone) | **Find My Mouse** spotlight |
| `Win+Alt+P` / `Win+Shift+J` | **Mouse Pointer Crosshairs** / **Mouse Jump** multi-monitor warp map |
| `Win+Alt+M` / `Win+Alt+A` | **Screen Ruler** (Bounds / Spacing / H / V) / **Quick Accent** Unicode picker |
| `Win+Ctrl+T` / `Win+Ctrl+Shift+T` | **Always On Top** (with glowing colored border) / **Crop and Lock** live cropped window |
| `Win+Ctrl+Alt+V` / `Win+Shift+Alt+V` | **Paste as Plain Text** / **Advanced Paste** transform palette |
| `Ctrl+Space` (desktop) | **Peek** / Quick Look selected desktop file |
| `Win+E` / `Win+Shift+E` | Custom file manager (or Explorer) / Windows Explorer |
| `Win+V` / `Win+Shift+V` | Clipboard history / Reusable snippet library |
| `Win+N` / `Win+A` | Notification center / Quick settings |
| `Win+W`, `Ctrl+Alt+W` | Visual Add Desktop Widget picker |
| `Win+Shift+P` / `Win+Shift+N` | Toggle docked widget panel / Dynamic Island & Notch |
| `Win+Shift+B` / `Win+Shift+W` | Launchpad / Mission Control |
| `Win+Shift+U` | Cycle all 7 Start menu layouts |
| `Win+Z`, `Win+Arrows`, `Win+Alt+1..9` | Snap layouts and custom Snap Zones |
| `Win+Ctrl+Left/Right/1..9`, `Win+Ctrl+D`, `Win+Ctrl+F4` | Switch, add, or close macOS-style Virtual Desktops / Spaces (`+Shift` moves active window) |
| `Shift+R` (desktop) / `Win+Shift+H` | Hide or restore all desktop icons, fences, and stack headers |
| `Win+Shift+I`, `Ctrl+Alt+S` | Open StarDesktop Settings |
| `Win+?` / `F2` | Shortcut Guide overlay / 5-tab interactive tutorial |
| `Esc` twice (≤ 350 ms) | Force-close active hung window or dialog |
| `Ctrl+Alt+R` | Restart StarDesktop |
| `Ctrl+Alt+Shift+R` | **Emergency restore Windows Explorer & quit StarDesktop** |

Every `Win+<key>` shortcut (except fixed system chords) is rebindable in **Settings → Keys** (`:hotkey`) with live `RegisterHotKey` conflict warnings.

---

## Building from Source

Requirements: Windows 10/11 with Visual Studio Build Tools (MSVC) + Windows 10/11 SDK, or MinGW-w64 (`w64devkit` x64/x86). Optional: Inno Setup 6/7 for the installer.

```cmd
build-all.bat        # Full release: x64 + x86 + Inno Setup installer + portable ZIP + self-test
build.bat            # 64-bit build -> StarDesktop.exe
build32.bat          # 32-bit build -> StarDesktop32.exe
build-xp.bat         # Windows XP SP3 32-bit edition (PE32 subsystem 5.01, w64devkit-x86) -> StarDesktopXP.exe
build-pe.bat         # WinPE edition -> StarDesktopPE.exe + StarDesktopPE32.exe
build-installer.bat  # Inno Setup installer -> dist\StarDesktop-Setup-<ver>.exe
build-portable.bat   # Portable ZIP -> dist\StarDesktop-Portable-<ver>.zip
```

### Verification (`--self-test`)

```cmd
StarDesktop.exe --self-test
```

Runs headless unit, layout, Win32 functional, watchdog, and 50 visual GDI+ render passes without modifying your active desktop session, writing `selftest.log` and returning exit code `0` on pass.

---

## Using as Your Default Windows Shell

Right-click the taskbar → **Default shell and alternate shell** → **Make StarDesktop the default shell (this user)** (or select the option during Inno Setup).

**Built-in safety nets:**
- Press **`Ctrl+Alt+Shift+R`** at any time to immediately start `explorer.exe` and exit StarDesktop.
- Hold **Shift** while signing in to boot into Explorer instead.
- Five crashes within a minute automatically launch Explorer; `--bare` disables third-party shell extensions and `--nowatchdog` disables the restart supervisor.

---

## License

Open source under the **MIT License** — see [LICENSE](LICENSE). Built by Nossy Drelich.

<!-- latest-release:start -->
## Latest release: StarDesktop 4.83.0

Released 2026-12-23. [Release notes](https://gitlab.com/ibay770/stardesktop/-/releases/v4.83.0)

Downloads:
- [SHA256SUMS](https://gitlab.com/-/project/89930332/uploads/e5e0ac50daf888ecdd721a17e03f1e7d/SHA256SUMS)
- [StarDesktop-AirBridge-Extension-4.83.0.zip](https://gitlab.com/-/project/89930332/uploads/2be6df2a3c31cc9e97d10ad6f01f22eb/StarDesktop-AirBridge-Extension-4.83.0.zip)
- [StarDesktop-XP-4.83.0.zip](https://gitlab.com/-/project/89930332/uploads/0cc19a09af95b0c548d772852ecd7c54/StarDesktop-XP-4.83.0.zip)
- [StarDesktop-Portable-x86-4.83.0.zip](https://gitlab.com/-/project/89930332/uploads/396666113d13eefb84ea5fd1b84c7a18/StarDesktop-Portable-x86-4.83.0.zip)
- [StarDesktop-Portable-4.83.0.zip](https://gitlab.com/-/project/89930332/uploads/53dc90a4c17377b48a47ddaa090831c4/StarDesktop-Portable-4.83.0.zip)
- [StarDesktop-Setup-4.83.0.exe](https://gitlab.com/-/project/89930332/uploads/204ecaa92316e222610e922177bf2626/StarDesktop-Setup-4.83.0.exe)

<!-- latest-release:end -->

**Mirrors:** [GitHub](https://github.com/testednation/StarDesktop) · [GitLab](https://gitlab.com/ibay770/stardesktop) · [GitFlic](https://gitflic.ru/project/ibay770/stardesktop)
