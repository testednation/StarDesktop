---
name: stardesktop-release
description: >-
  Build, self-test, package, update README/latest.txt, push to GitLab, and publish versioned StarDesktop releases (x64 + x86 + Inno Setup installer + portable ZIP) using C:\BuildTools and BrowserOS neo. Use when the user asks to build, test, version, package, or publish a StarDesktop release.
---

# StarDesktop Build, Self-Test & GitLab Release Runbook

## Repository & Tooling Locations
- **Workspace**: `C:\Users\Administrator\Documents\StarDesktop`
- **GitLab remote**: `gitlab` -> `git@gitlab.com:ibay770/stardesktop.git` (web: `https://gitlab.com/ibay770/stardesktop`)
- **Version source of truth**: `version.h` (`MS_VER_MAJOR`, `MS_VER_MINOR`, `MS_VER_PATCH`, `MS_VER_STR`, `MS_VER_WSTR`)
- **MSVC toolset**: `C:\BuildTools\VC\Tools\MSVC\<newest>` (e.g., `14.52.37025`)
- **Windows SDK 10**: check `C:\Program Files (x86)\Windows Kits\10` first; fallback to `C:\Windows.old\Program Files (x86)\Windows Kits\10` (`10.0.26100.0`)
- **Inno Setup 6/7**: check `C:\Program Files (x86)\Inno Setup 6\ISCC.exe` / `C:\Program Files\Inno Setup 7\ISCC.exe`; fallback to `C:\Windows.old\Program Files (x86)\Inno Setup 6\ISCC.exe`
- **GitLab SSH key**: if `~/.ssh/id_ed25519` is absent, use `C:/Windows.old/Users/Administrator/.ssh/id_ed25519_gitlab` via `GIT_SSH_COMMAND` (always pass `-c safe.directory=C:/Users/Administrator/Documents/StarDesktop` if git reports dubious ownership).

## Important Architectural Notes
- **Single-file pure Win32/GDI+ C++17 (`main.cpp`)** with zero external runtime DLLs.
- **Vendored C++/WinRT headers** live in `winrt/` (`Windows.Media.Control` only). Do **not** `#include` additional SDK `cppwinrt/` headers (causes `CPPWINRT_VERSION` mismatch `error C2338`); use native Win32 APIs, lazy `LoadLibraryW`/`GetProcAddress`, or hidden PowerShell WinRT invocation instead.
- **WinPE (`STAR_PE`) compatibility**: `wlanapi.dll` and `comctl32.dll` have lazy shims at the top of `main.cpp` under `#ifdef STAR_PE`. If adding a new `Wlan*` API call, add its matching `STAR_PE` shim too.
- **SEH (`__try`) rule**: never mix `__try` with C++ objects that require unwinding (`std::vector`, `std::wstring`) in the same function (`error C2712`); wrap `__try` in a tiny POD-only helper.
- **Floating widgets (`CLS_SKIN`) use `WS_EX_LAYERED` + `UpdateLayeredWindow(ULW_ALPHA)`**: `InvalidateRect()` will NOT repaint them; always call `CwRenderFloating(idx)` / `CwRenderAllFloating()` (which calls `SkinRender(hw)`). Live SMTC and Weather feeds check `CwHasMedia()` / `CwHasWeather()` so standalone floating widgets update even when the docked Widget Panel and Dynamic Island are off.

## 1. Bump Version & Changelog
1. Update `version.h` (`MS_VER_MAJOR`, `MS_VER_MINOR`, `MS_VER_PATCH`, `MS_VER_STR`, `MS_VER_WSTR`).
2. Prepend the new `## <ver>` section to `CHANGELOG.md`.
3. Add non-destructive checks in `RunSelfTest()` inside `main.cpp` (never mutate real user registry/settings during `--self-test` — use a temporary scratch key like `HKCU\Software\StarDesktop\_SelfTest*` and restore any in-memory globals afterward).

## 2. Build x64 & x86 and Run `--self-test`
```powershell
$sdk = if (Test-Path 'C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0') {
    'C:\Program Files (x86)\Windows Kits\10'
} else {
    'C:\Windows.old\Program Files (x86)\Windows Kits\10'
}
$env:BT = 'C:\BuildTools'
$env:SDK = $sdk
$env:MS_NOPAUSE = '1'

# 64-bit build -> StarDesktop.exe & StarDesktop-v<ver>.exe
cmd /c build.bat x64

# 32-bit build -> StarDesktop32.exe & StarDesktop32-v<ver>.exe
cmd /c build.bat x86

# Self-test both (GUI subsystem: MUST use Start-Process -Wait -PassThru!)
$p64 = Start-Process -FilePath '.\StarDesktop.exe' -ArgumentList '--self-test' -Wait -PassThru
$p32 = Start-Process -FilePath '.\StarDesktop32.exe' -ArgumentList '--self-test' -Wait -PassThru
Write-Output "x64=$($p64.ExitCode) x86=$($p32.ExitCode)"
Get-Content selftest.log | Select-String -Pattern 'render passes \(all\)|RESULT:|FAIL'
```
Confirm both exit codes are `0`, `48 ok, 0 failed` render passes, and `RESULT: all checks passed`.

## 3. Package Installer & Portable ZIP + Compute SHA-256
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
Get-FileHash "dist\StarDesktop-Setup-$ver.exe", "dist\StarDesktop-Portable-$ver.zip" -Algorithm SHA256 | Format-List
```

## 4. Update `README.md` & `latest.txt`, Commit, Tag & Push to GitLab
1. Update `README.md` with the new `v<ver>` release badge, Download table + lowercase SHA-256 hashes, Highlights, and Launcher Syntax rows.
2. Update line 1 of `latest.txt` to `<ver>`.
3. Commit, tag, and push to `gitlab`:
```powershell
$ver = (Select-String -Path version.h -Pattern 'MS_VER_STR\s+"([^"]+)"').Matches[0].Groups[1].Value
git -c safe.directory=C:/Users/Administrator/Documents/StarDesktop add main.cpp version.h CHANGELOG.md README.md latest.txt
git -c safe.directory=C:/Users/Administrator/Documents/StarDesktop commit -m "Release $ver: <summary>"
git -c safe.directory=C:/Users/Administrator/Documents/StarDesktop tag -f "v$ver"
$env:GIT_SSH_COMMAND = 'ssh -i "C:/Windows.old/Users/Administrator/.ssh/id_ed25519_gitlab" -o IdentitiesOnly=yes -o StrictHostKeyChecking=accept-new'
git -c safe.directory=C:/Users/Administrator/Documents/StarDesktop push gitlab main
git -c safe.directory=C:/Users/Administrator/Documents/StarDesktop push gitlab "v$ver"
```

## 5. Publish GitLab Release via BrowserOS neo
Use the `browseros-neo` MCP server (`mark_skill_run` -> `name_session` -> `run`, passing the returned `session` ID on every call):
1. Call `mark_skill_run` with `name: "neo-stardesktop-gitlab-release"` (or `"neo-gitlab-release-upload"`), then `name_session` using the returned `session`.
2. In `run`: `browser.open('https://gitlab.com/ibay770/stardesktop/-/releases/new')`, click the Tag selector button, snapshot with `depth: 10`, click `v<ver>`, and fill `Release title` (`StarDesktop <ver>`).
3. Click `"Attach a file or image"` -> `page.upload(null, ['C:\\Users\\Administrator\\Documents\\StarDesktop\\dist\\StarDesktop-Setup-<ver>.exe'])`, and poll `document.querySelector('#release-notes').value` via `page.evaluateInPage` (do **not** use `waitForText`, which misses textarea values!) until `(/uploads/<hash>/StarDesktop-Setup-<ver>.exe)` appears. Repeat for `StarDesktop-Portable-<ver>.zip`.
4. Fill **Release notes** with the changelog + Downloads table (using relative `/uploads/<hash>/<file>` links and lowercase SHA-256 checksums).
5. Click `"Add another link"`, fill both full URLs (`https://gitlab.com/ibay770/stardesktop/uploads/<hash>/<file>`), Link titles, and `page.selectOption(typeRef, 'Package')`:
   - `StarDesktop-Setup-<ver>.exe (Windows Installer x64/x86)`
   - `StarDesktop-Portable-<ver>.zip (Portable x64 + x86)`
6. Click **Create release**, wait for the setup filename on the published page, verify `page.info()` and `page.read()` contain both files and SHA-256 checksums, and call `page.close()`.
