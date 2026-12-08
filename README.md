<p align="center">
  <img src="assets/StarDesktop-512.png" width="144" alt="StarDesktop icon">
</p>

<h1 align="center">StarDesktop</h1>

<p align="center">
  <strong>A fast, zero-dependency replacement Windows shell written in pure C++ (Win32 + GDI+).</strong><br>
  Real shell desktop icons, customizable taskbars, 7 Start menu styles, native NTFS MFT instant search, Launchpad, Mission Control, Dynamic Island, floating glass widgets, and built-in system utilities — all in a single executable.
</p>

<p align="center">
  <a href="https://gitlab.com/ibay770/stardesktop/-/releases/v4.65.0"><img src="https://img.shields.io/badge/release-v4.65.0-blue?style=flat-square" alt="Release v4.65.0"></a>
  <img src="https://img.shields.io/badge/platform-Windows%2010%20%2F%2011%20(x64%20%26%20x86)-0078D6?style=flat-square" alt="Windows 10/11">
  <img src="https://img.shields.io/badge/stack-C%2B%2B%20%7C%20Win32%20%7C%20GDI%2B-informational?style=flat-square" alt="C++ Win32 GDI+">
  <img src="https://img.shields.io/badge/dependencies-Zero%20external%20DLLs-brightgreen?style=flat-square" alt="Zero DLLs">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-green?style=flat-square" alt="MIT License"></a>
</p>

---

## Download (`v4.65.0`)

Grab the latest release from [GitLab Releases](https://gitlab.com/ibay770/stardesktop/-/releases/v4.65.0):

| Package | Description | SHA-256 |
| --- | --- | --- |
| [`StarDesktop-Setup-4.65.0.exe`](https://gitlab.com/ibay770/stardesktop/-/releases/v4.65.0) | Inno Setup installer (auto-selects 64-bit or 32-bit, optional default shell registration, clean uninstaller) | `164a5fffd04e53fc60cee1182a7f4f4e0e39cd84bf0a2396da964c6d26b5014f` |
| [`StarDesktop-Portable-4.65.0.zip`](https://gitlab.com/ibay770/stardesktop/-/releases/v4.65.0) | Self-contained portable archive with both `StarDesktop.exe` (x64) and `StarDesktop32.exe` (x86) — zero external DLLs | `52d3e88162373b1c6c93297c3020b4ced97dbe18435f887d5e2d3cd3c0202e3f` |

> **Try safely first:** Run `StarDesktop.exe` as a normal app before setting it as your default Windows shell. Press **`Ctrl+Alt+Shift+R`** at any time to immediately restore Windows Explorer and exit StarDesktop, or **`Ctrl+Alt+R`** to restart StarDesktop.

---

## Highlights

- **Single Executable, Zero Runtime:** Pure Win32 + GDI+ with no .NET, Electron, WebView2, or third-party DLLs. Settings live in `HKCU\Software\StarDesktop`; logs and caches in `%LOCALAPPDATA%\StarDesktop`.
- **Native Direct NTFS MFT File Search (`4.61+`):** Reads the NTFS Master File Table directly (`FSCTL_ENUM_USN_DATA`) and tracks live file changes incrementally via the USN Journal (`FSCTL_READ_USN_JOURNAL`) — no voidtools Everything service or external DLL required. Automatic Fast Scan fallback on non-NTFS drives or standard user sessions.
- **Powerful Search & Launcher (`Alt+Space` / `Win+S` / `Win+Q`):**
  - Operators: `ext:pdf;docx`, `folder:` / `dir:`, `file:`, `path:docs`, `!exclude`, `size:>100mb`, `size:<1gb`, `dm:today|yesterday|thisweek|thismonth|thisyear|YYYY-MM-DD`, `in:<text>` (file content grep), wildcards (`*`, `?`), and typo-tolerant fuzzy matching (`chrmoe` → `chrome.exe`, `ntpd` → `notepad.exe`).
  - Built-in calculator with history, unit/currency converter, color preview, Command Prompt (`>`) & PowerShell (`>>`) runner, browser bookmarks (`b <query>`), clipboard history, notes, process killer, window switcher, right-click file actions (SHA-256, ZIP, Terminal, GDI+ image convert), and colon commands (`:repair`, `:sysrepair`, `:clean`, `:startupmgr`, `:audio`, `:ports`, `:awake`, `:pick`, `:pinclip`, `:ocr`, `:dns`, `:firewall`, `:privacy`, `:proxy`, `:hosts`, `:workspace`, `:power`, `:gamemode`, `:location`, `:hash`, `:imgconv`, `:diag`, `:usb`, `:screentime`, `:mic`, `:uninstall`, `:gallery`, `:backup`, `:restore`).
- **7 Start Menu Layouts (`Win+Shift+U`):** Classic, Metro Live Tiles, Windows 7 (OpenShell style), Windows XP, Windows Vista, Windows 11 centered card, and Windows 10 Live Tiles — switchable in place without reopening.
- **Customizable Multi-Monitor Taskbars & ExtraDock:** Dock to any screen edge, real Acrylic blur-behind (`SetWindowCompositionAttribute`), grouped window buttons with grid hover previews, custom nested taskbar menus & live folder menus, jump lists, per-monitor themes/accents, notification center (`Win+N`), quick settings (`Win+A`), and resizable flyouts.
- **Desktop, Fences, Launchpad & Mission Control:** Real shell desktop icons with Quick Look (`Space`), 4-page Desktop Fences with per-page wallpapers, Launchpad app grid (`Win+Shift+B`), Mission Control (`Win+Shift+W`), custom Snap Zones (`Win+Z`), and per-app/per-window rules (`Win+Shift+R`).
- **Dynamic Island / Taskbar Notch & Glass Desktop Widgets (`Win+W`):** Visual 2×4 Add Widget picker with Dark Glass, Liquid Glass, and Candy Glass surfaces, `:gallery` widget pack (`network.ini`, `battery.ini`, `calendar.ini`, `screentime.ini`, `usb.ini`), live tokens (`%net%`, `%battery%`, `%mic%`, `%usb%`, `%screentime%`, `%topapp%`, `%awake%`, `%power%`, `%gamemode%`, `%location%`, `%media%`, `%weather%`, `%focus%`, `%week%`, `%doy%`, `%daysleft%`), and custom `.ini` widget skins.
- **System, Privacy, Network & Productivity Suite (`4.63–4.65`):**
  - **System Repair & Maintenance (`:sysrepair`, `:clean`, `:startupmgr`, `:audio`, `:ports`):** Background `DISM` + `SFC` health repair & Windows Update cache reset, temp/shader/thumbcache/Recycle Bin disk cleaner, Task Manager-compatible startup app toggle, one-click audio playback device switcher (also in Volume right-click menu), and live TCP port & PID inspector.
  - **Power-User Tools (`:awake`, `:pick`, `:pinclip`, `:ocr`):** Keep-Awake / Caffeine timer, multi-monitor 11×11 zoomed Screen Color Picker & pixel ruler, always-on-top Pin Clipboard Image overlay with wheel opacity, and drag-select Windows WinRT OCR text grab.
  - **Network, Privacy & Location (`:repair`, `:dns`, `:firewall`, `:privacy`, `:proxy`, `:hosts`, `:location`):** One-click non-blocking Internet Repair, DNS preset switcher (DHCP, Cloudflare, Google, Quad9, AdGuard), per-app outbound Windows Firewall blocker, CapabilityAccessManager Privacy Dashboard with live camera/mic Dynamic Island dot, system proxy & hosts viewer, and automatic Windows Location allow (`:location`).
  - **Workspaces, Power Plans & Game Mode (`:workspace`, `:power`, `:gamemode`):** Save/restore open multi-monitor window layouts, switch Windows power plans from `:power` or the Battery right-click menu, and auto-boost DND + High Performance during fullscreen games.
  - **Password-manager-aware clipboard history (`Win+V`):** Respects `ExcludeClipboardContentFromMonitorProcessing`, `CanIncludeInClipboardHistory`, and `Clipboard Viewer Ignore`, and ignores copies from 1Password, Bitwarden, KeePass/KeePassXC, Dashlane, LastPass, NordPass, Proton Pass, RoboForm, Enpass, and Keeper.
  - **USB Safe-Eject (`:usb`), Screen Time (`:screentime`), Mic Mute (`:mic`), Quick Uninstaller (`:uninstall`), & Diagnostics (`:diag`).**

---

## Launcher Syntax

| You type | What you get |
| --- | --- |
| `<name>` | Apps, files, and folders via native NTFS MFT (`ext:pdf;docx`, `folder:`, `file:`, `path:docs`, `!tmp`, `size:>100mb`, `dm:today`, `in:todo`, `report*2026*.pdf`) with fuzzy fallback |
| `b <query>` / `:bookmarks` | Search local BrowserOS, Chrome, Edge, Brave & Vivaldi bookmarks |
| `> dir` / `>> Get-Process` | Run in Command Prompt or PowerShell, or preview hidden output |
| `= 2+2*3`, `20% of 150`, `sqrt(2)` | Calculator with history (`=` lists history, `ans` is last result) |
| `5 km to mi`, `100 usd to eur` | Unit and currency conversion |
| `#ff8800`, `rgb(255,136,0)` | Color preview in hex, RGB, and HSL |
| `? <query>` | Web search |
| `clip`, `note <text>`, `kill <name>`, `w <title>` | Clipboard history, sticky notes, end process, switch window |
| `:diag`, `:mft`, `:reindex`, `:frequent` | Live diagnostics & hotkey conflict report, MFT index stats, reindex, top opened files |
| `:repair`, `:dns`, `:firewall`, `:proxy`, `:hosts` | Internet repair, DNS switcher, per-app firewall blocker, system proxy toggle, hosts file viewer |
| `:sysrepair`, `:clean`, `:startupmgr`, `:audio`, `:ports` | DISM/SFC health repair, temp/cache disk cleaner, startup manager, audio output switch, TCP port inspector |
| `:awake`, `:pick`, `:pinclip`, `:ocr` | Keep-Awake timer, screen color picker & pixel ruler, pin clipboard image on top, WinRT OCR text grab |
| `:workspace`, `:power`, `:gamemode`, `:privacy`, `:location` | Window layout workspaces, power plan switcher, auto Game Mode, privacy dashboard, auto-allow location |
| `:hash`, `:imgconv`, `:usb`, `:screentime`, `:mic`, `:uninstall` | SHA-256 checksum, GDI+ image convert, USB safe-eject, screen time, mic mute, quick uninstaller |
| `:gallery`, `:widget`, `:widgets`, `:notch`, `:remote` | Install gallery widgets, open widget picker, toggle panel/notch, open Wi-Fi Remote Deck (`:8973`) |
| `:backup`, `:restore`, `:export`, `:import` | Full `HKCU\Software\StarDesktop` backup/restore or portable layout export/import |
| `:hotkey`, `:lang`, `:tutorial`, `:shellsettings` | Rebind shortcuts, switch language (EN/ZH), open 5-tab interactive walkthrough, open Settings |

In the result list: **Enter** opens, **Ctrl+Enter** runs as administrator, **Shift+Enter** opens containing folder, **Alt+Enter** shows properties, **F3** toggles preview pane, **Ctrl+Space** opens Quick Look, **Ctrl+D** pins to desktop, **Ctrl+P** pins to taskbar.

---

## Key Shortcuts

| Keys | Action |
| --- | --- |
| `Win` | Toggle Start menu (tap again to close) |
| `Alt+Space`, `Win+S`, `Win+Q` | Spotlight-style launcher |
| `Win+E` / `Win+Shift+E` | Custom file manager (or Explorer) / Windows Explorer |
| `Win+V` / `Win+Shift+V` | Clipboard history / Reusable snippet library |
| `Win+N` / `Win+A` | Notification center / Quick settings |
| `Win+W`, `Ctrl+Alt+W` | Visual Add Desktop Widget picker |
| `Win+Shift+P` / `Win+Shift+N` | Toggle docked widget panel / Dynamic Island & Notch |
| `Win+Shift+B` / `Win+Shift+W` | Launchpad / Mission Control |
| `Win+Shift+U` | Cycle all 7 Start menu layouts |
| `Win+Z`, `Win+Arrows`, `Win+Alt+1..9` | Snap layouts and custom Snap Zones |
| `Win+Ctrl+Left/Right/1..9` | Switch virtual desktop (`+Shift` moves active window) |
| `Win+Shift+I`, `Ctrl+Alt+S` | Open StarDesktop Settings |
| `Win+?` / `F2` | Shortcut Guide overlay / 5-tab interactive tutorial |
| `Esc` twice (≤ 350 ms) | Force-close active hung window or dialog |
| `Ctrl+Alt+R` | Restart StarDesktop |
| `Ctrl+Alt+Shift+R` | **Emergency restore Windows Explorer & quit StarDesktop** |

Every `Win+<key>` shortcut (except fixed system chords) is rebindable in **Settings → Keys** (`:hotkey`) with live `RegisterHotKey` conflict warnings.

---

## Building from Source

Requirements: Windows 10/11, Visual Studio Build Tools (MSVC), and the Windows 10/11 SDK. Optional: Inno Setup 6/7 for the installer.

```cmd
build-all.bat        # Full release: x64 + x86 + Inno Setup installer + portable ZIP + self-test
build.bat            # 64-bit build -> StarDesktop.exe
build32.bat          # 32-bit build -> StarDesktop32.exe
build-pe.bat         # WinPE edition -> StarDesktopPE.exe + StarDesktopPE32.exe
build-installer.bat  # Inno Setup installer -> dist\StarDesktop-Setup-<ver>.exe
build-portable.bat   # Portable ZIP -> dist\StarDesktop-Portable-<ver>.zip
```

### Verification (`--self-test`)

```cmd
StarDesktop.exe --self-test
```

Runs headless unit, layout, Win32 functional, watchdog, and 48 visual GDI+ render passes without modifying your active desktop session, writing `selftest.log` and returning exit code `0` on pass.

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
