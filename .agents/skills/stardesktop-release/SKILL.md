---
name: stardesktop-release
description: >-
  Clean legacy version artifacts, build x64 + x86, run the full 460-check functional self-test suite, package Inno Setup installer + portable ZIP, update README/latest.txt, push to GitLab via SSH, and publish versioned StarDesktop GitLab Releases using C:\BuildTools and the dedicated Helium MCP server. Use when the user asks to build, test, clean old versions, version, package, or publish a StarDesktop release.
---

# StarDesktop Build, Functional Self-Test & GitLab Release Runbook

## Repository & Tooling Locations
- **Workspace**: `C:\Users\Administrator\Documents\StarDesktop`
- **GitLab remote**: `gitlab` -> `git@gitlab.com:ibay770/stardesktop.git` (web: `https://gitlab.com/ibay770/stardesktop`)
- **Version source of truth**: `version.h` (`MS_VER_MAJOR`, `MS_VER_MINOR`, `MS_VER_PATCH`, `MS_VER_STR`, `MS_VER_WSTR`)
- **MSVC toolset**: `C:\BuildTools\VC\Tools\MSVC\<newest>` (e.g., `14.52.37025`); fallback to **MinGW-w64 (`w64devkit`)**: `C:\tools\w64devkit\bin\g++.exe` (x64) + `C:\tools\w64devkit-x86\bin\g++.exe` (x86) with `-std=c++20 -fcoroutines -include version -include mingw-compat.h -O1 -s -Wa,-mbig-obj -fpermissive -municode` (build x64 and x86 sequentially to avoid peak RAM contention, and keep `#pragma GCC optimize("O0")` around `RunSelfTestRender`..`RunSelfTest`).
- **Windows SDK 10**: check `C:\Program Files (x86)\Windows Kits\10` first; fallback to `C:\Windows.old\Program Files (x86)\Windows Kits\10` (`10.0.26100.0`)
- **Inno Setup 6/7**: check `C:\tools\InnoSetup\ISCC.exe`, `C:\Program Files\Inno Setup 7\ISCC.exe`, `C:\Program Files (x86)\Inno Setup 6\ISCC.exe`; fallback to `C:\Windows.old\Program Files (x86)\Inno Setup 6\ISCC.exe`
- **Local silent in-place upgrade**: `Start-Process "dist\StarDesktop-Setup-<ver>.exe" -ArgumentList "/VERYSILENT","/NORESTART" -Wait` cleanly closes running shell + watchdog, replaces `C:\Program Files\StarDesktop\StarDesktop.exe` preserving HKCU/`%LOCALAPPDATA%\StarDesktop`, and relaunches.
- **GitLab SSH key**: if `~/.ssh/id_ed25519` is absent, use `C:/Windows.old/Users/Administrator/.ssh/id_ed25519_gitlab` via `GIT_SSH_COMMAND` (always pass `-c safe.directory=C:/Users/Administrator/Documents/StarDesktop` if git reports dubious ownership).
- **Helium MCP (`helium`)**: `@playwright/mcp` v0.0.87 connected to Helium CDP (`http://127.0.0.1:9222`) using persistent GitLab-signed-in profile `C:\Users\Administrator\AppData\Local\imput\Helium\McpProfile`.

## Important Architectural Notes
- **Pure Win32/GDI+ C++17 (`main.cpp` + `feat_*.h`)** with zero external runtime DLLs.
- **Vendored C++/WinRT headers** live in `winrt/` (`Windows.Media.Control` only). Do **not** `#include` additional SDK `cppwinrt/` headers (causes `CPPWINRT_VERSION` mismatch `error C2338`); use native Win32 APIs, lazy `LoadLibraryW`/`GetProcAddress`, or hidden PowerShell WinRT invocation instead.
- **WinPE (`STAR_PE`) compatibility**: `wlanapi.dll` and `comctl32.dll` have lazy shims at the top of `main.cpp` under `#ifdef STAR_PE`. If adding a new `Wlan*` API call, add its matching `STAR_PE` shim too.
- **SEH (`__try`) rule**: never mix `__try` with C++ objects that require unwinding (`std::vector`, `std::wstring`) in the same function (`error C2712`); wrap `__try` in a tiny POD-only helper.
- **GDI+ lifetime rule**: always destroy `Gdiplus::Bitmap` / `Gdiplus::Graphics` inside an inner `{ ... }` scope *before* calling `GdiplusShutdown(tok)` (destroying GDI+ objects after shutdown deadlocks/hangs `--self-test`).
- **Floating widgets (`CLS_SKIN`) & Space HUD (`CLS_VDHUD`) use `WS_EX_LAYERED` + `UpdateLayeredWindow(ULW_ALPHA)`**: keep the 32-bit DIB selected in `mdc` during `UpdateLayeredWindow` with `Graphics::Flush(FlushIntentionSync)`, and never `SetWindowPos(..., HWND_BOTTOM)` on floating widgets (keep `g_desktop` / `SecWall` pinned to `HWND_BOTTOM` via `WM_WINDOWPOSCHANGING` instead).
- **Per-Monitor DPI typography**: `DrawTextC` uses `UnitPoint` (auto-scales with DPI), so desktop icons (`CellW`, `CellH`, `DeskLabelTop`, `DeskLabelH`), Settings (`ST_ROWH >= 48`), and flyouts must maintain non-overlapping bounds and generous padding.
- **Zero-delay Windows logon shell rules (critical for `Winlogon\Shell`)**:
  - Always call `SignalShellReadyEvents()` (`ShellDesktopSwitchEvent`, `ShellReadyEvent`, `msgina: ShellReadyEvent`) immediately after frame 1 of `g_desktop` + `g_taskbar` is painted so `winlogon`/`LogonUI` never stalls on its 30-second timeout.
  - Keep `RunWatchdog()` pumping its queue via `PeekMessageW` + `MsgWaitForMultipleObjects(..., QS_ALLINPUT)` so `userinit.exe`'s `WaitForInputIdle()` returns in `< 1 ms`.
  - Keep `ApplyWorkArea()` / `SecApplyWorkAreas()` non-blocking (`SPI_SETWORKAREA` with `0` flags + `SendNotifyMessageW(HWND_BROADCAST, WM_SETTINGCHANGE, SPI_SETWORKAREA, 0)`), and keep heavy I/O/COM/network startup inside `RunDeferredStartup()` (one-shot `WM_TIMER` id `20` on `g_taskbar`, `15 ms` after the message loop starts).

## 1. Clean Old Versions & Build Clutter (Optional / On Request)
Remove legacy versioned EXEs, old `dist/` packages, and untracked scratch probe folders (`gen/`, `gentest/`, legacy `*.log`, `Everything*.dll`) while preserving git-tracked `tmplib/` (used by `build.bat` as `uuid.lib` fallback):
```powershell
$root = 'c:\Users\Administrator\Documents\StarDesktop'
Get-ChildItem -Path $root -File | Where-Object {
    $_.Name -match '^StarDesktop(32)?-v\d+\.\d+\.\d+\.exe$' -or
    $_.Name -in @('StarDesktop-running.exe','StarDesktop_pe.exe','StarDesktop_pe.map','StarDesktopPE.exe','StarDesktopPE.map','StarDesktopPE32.exe','StarDesktopPE32.map','Everything32.dll','Everything64.dll','build-installer.log','build-x64.log','build-x86.log','selftest-run.log','selftest32-run.log','selftest32.log','smtc-probe.obj','test_icons.obj')
} | Remove-Item -Force
if (Test-Path "$root\dist") { Get-ChildItem "$root\dist" -Force | Remove-Item -Recurse -Force }
foreach ($d in @('gen','gentest')) { if (Test-Path "$root\$d") { Remove-Item -Recurse -Force "$root\$d" } }
```

## 2. Bump Version, Changelog & Self-Tests
1. Update `version.h` (`MS_VER_MAJOR`, `MS_VER_MINOR`, `MS_VER_PATCH`, `MS_VER_STR`, `MS_VER_WSTR`).
2. Prepend the new `## <ver>` section to `CHANGELOG.md`.
3. Add non-destructive functional checks in `RunSelfTest()` inside `main.cpp` (never mutate real user registry/settings — restore all modified globals and registry keys before returning). Keep `#pragma optimize("", off)` around `RunSelfTestRender`..`RunSelfTest`.

## 3. Build x64 & x86 and Run Full `--self-test`
```powershell
$sdk = if (Test-Path 'C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0') {
    'C:\Program Files (x86)\Windows Kits\10'
} else {
    'C:\Windows.old\Program Files (x86)\Windows Kits\10'
}
$env:BT = 'C:\BuildTools'
$env:SDK = $sdk
$env:MS_NOPAUSE = '1'

cmd /c build.bat x64
cmd /c build.bat x86

# GUI subsystem: use Start-Process -PassThru with a 30s timeout guard
$p64 = Start-Process -FilePath '.\StarDesktop.exe' -ArgumentList '--self-test' -PassThru
if (-not $p64.WaitForExit(30000)) { $p64.Kill(); throw "x64 --self-test timed out!" }
$ok64 = (Get-Content selftest.log | Select-String '\[ ok \]').Count
$fail64 = (Get-Content selftest.log | Select-String '\[FAIL\]').Count

$p32 = Start-Process -FilePath '.\StarDesktop32.exe' -ArgumentList '--self-test' -PassThru
if (-not $p32.WaitForExit(30000)) { $p32.Kill(); throw "x86 --self-test timed out!" }
$ok32 = (Get-Content selftest.log | Select-String '\[ ok \]').Count
$fail32 = (Get-Content selftest.log | Select-String '\[FAIL\]').Count

Write-Output "x64=$($p64.ExitCode) ($ok64 ok, $fail64 failed) | x86=$($p32.ExitCode) ($ok32 ok, $fail32 failed)"
Get-Content selftest.log | Select-String -Pattern 'render passes \(all\)|RESULT:|\[FAIL\]'
```
Confirm both exit codes are `0`, `0 failed` (460+ ok), `48 ok, 0 failed` render passes, and `RESULT: all checks passed`.

## 4. Package Installer & Portable ZIP + Compute SHA-256
```powershell
$iscc = @(
    'C:\Program Files\Inno Setup 7\ISCC.exe',
    'C:\Program Files (x86)\Inno Setup 6\ISCC.exe',
    'C:\Windows.old\Program Files (x86)\Inno Setup 6\ISCC.exe'
) | Where-Object { Test-Path $_ } | Select-Object -First 1

$env:ISCC = $iscc
$env:MS_NOPAUSE = '1'
cmd /c build-installer.bat
cmd /c build-portable.bat

$ver = (Select-String -Path version.h -Pattern 'MS_VER_STR\s+"([^"]+)"').Matches[0].Groups[1].Value
Get-FileHash "dist\StarDesktop-Setup-$ver.exe", "dist\StarDesktop-Portable-$ver.zip" -Algorithm SHA256 | ForEach-Object {
    "$($_.Path) | size=$((Get-Item $_.Path).Length) | sha256=$($_.Hash.ToLower())"
}
```

## 5. Update `README.md` & `latest.txt`, Commit, Tag & Push to GitLab
1. Update `README.md` with the new `v<ver>` release badge, Download table + lowercase SHA-256 hashes, Highlights, Launcher Syntax, and Key Shortcuts.
2. Update line 1 of `latest.txt` to `<ver>`.
3. Commit all modified/added source & skill files, tag `v<ver>`, and push to `gitlab`:
```powershell
$ver = (Select-String -Path version.h -Pattern 'MS_VER_STR\s+"([^"]+)"').Matches[0].Groups[1].Value
git -c safe.directory=C:/Users/Administrator/Documents/StarDesktop add main.cpp feat_*.h version.h CHANGELOG.md README.md latest.txt .agents/skills/stardesktop-release/SKILL.md
git -c safe.directory=C:/Users/Administrator/Documents/StarDesktop commit -m "Release $ver: <summary>"
git -c safe.directory=C:/Users/Administrator/Documents/StarDesktop tag -f "v$ver"
$env:GIT_SSH_COMMAND = 'ssh -i "C:/Windows.old/Users/Administrator/.ssh/id_ed25519_gitlab" -o IdentitiesOnly=yes -o StrictHostKeyChecking=accept-new'
git -c safe.directory=C:/Users/Administrator/Documents/StarDesktop push gitlab main
git -c safe.directory=C:/Users/Administrator/Documents/StarDesktop push gitlab "v$ver"
```

## 6. Publish GitLab Release via Helium MCP (`helium`)
1. **Ensure Helium CDP on port 9222 is running** (`Invoke-RestMethod http://127.0.0.1:9222/json/version`). If not running, launch as a background daemon (`IsDaemon: true`):
   `Start-Process -FilePath 'C:\Helium\Application\chrome.exe' -ArgumentList '--remote-debugging-port=9222','--user-data-dir=C:\Users\Administrator\AppData\Local\imput\Helium\McpProfile' -Wait`
2. **Stage the two release binaries** into `@playwright/mcp`'s allowed upload root:
   `C:\Users\Administrator\AppData\Local\Programs\antigravity\.playwright-mcp\StarDesktop-Setup-<ver>.exe` and `StarDesktop-Portable-<ver>.zip`.
3. **Open a dedicated new tab** with `helium.browser_tabs(action="new", url="https://gitlab.com/ibay770/stardesktop/-/releases/new")` (never disturb other open tabs).
4. **Select tag & fill title**:
   - Snapshot `main`, click `"Tag name (required)"`, click option `v<ver>`, and fill `Release title` (`StarDesktop <ver>`).
5. **Upload both binaries** one by one:
   - Click `"Attach a file or image"` -> `browser_file_upload` with the staged `.exe`, then poll `document.querySelector('#release-notes').value` via `browser_evaluate` until `(/uploads/<hash>/StarDesktop-Setup-<ver>.exe)` appears.
   - Repeat for `StarDesktop-Portable-<ver>.zip` to capture its `/uploads/<hash>/...` path.
6. **Fill Release notes** (`browser_type` on the Release notes textarea) with changelog + Downloads Markdown table (relative `/uploads/<hash>/<file>` links + lowercase SHA-256).
7. **Attach both Release Asset Package links**:
   - Click `"Add another link"`, snapshot the Release assets section, and call `browser_fill_form` for both rows:
     - `https://gitlab.com/ibay770/stardesktop/uploads/<hash>/StarDesktop-Setup-<ver>.exe` | `StarDesktop-Setup-<ver>.exe (Windows Installer x64/x86)` | `Package`
     - `https://gitlab.com/ibay770/stardesktop/uploads/<hash>/StarDesktop-Portable-<ver>.zip` | `StarDesktop-Portable-<ver>.zip (Portable x64 + x86)` | `Package`
   - Trigger Vue re-validation via `browser_evaluate` (dispatch `focus` -> `input` -> `change` -> `blur` on `#asset-url-0`, `#asset-link-name-0`, `#asset-url-1`, `#asset-link-name-1`) so **Create release** becomes enabled!
8. **Publish & Verify**:
   - Click **Create release**, verify the live release page `https://gitlab.com/ibay770/stardesktop/-/releases/v<ver>` contains both filenames, both SHA-256 checksums, and all 4 `/uploads/` links.
   - Remove the two temporary staged copies from `C:\Users\Administrator\AppData\Local\Programs\antigravity\.playwright-mcp\` and close ONLY your dedicated Helium tab (`browser_tabs(action="close", index=<tabIdx>)`).
