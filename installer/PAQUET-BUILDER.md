# Building the installer with Paquet Builder

I could not open your Paquet Builder folder from here and its project file (.pbp or similar) is a binary format I cannot write, so this is a checklist for building the project yourself. Everything the project needs is already in this package. The Inno Setup script `StarDesktop.iss` and the PowerShell installer `Install-StarDesktop.ps1` in this folder do the same job and can serve as a reference for what the installer should do.

## Files to add

Build the program first (`build.bat`, and `build32.bat` if you want a 32-bit installer), then add these to the project. Install them to the program folder, normally `%ProgramFiles%\StarDesktop`.

| Source | Install as | Notes |
| --- | --- | --- |
| `StarDesktop.exe` | `StarDesktop.exe` | 64-bit build |
| `StarDesktop32.exe` | `StarDesktop.exe` | only for a 32-bit installer, instead of the line above |
| `Everything64.dll` (`Everything32.dll` for 32-bit) | same name | optional, StarDesktop downloads it when it is missing |
| `assets\StarDesktop.ico` | `StarDesktop.ico` | shortcut and uninstall icon |
| `README.md`, `CHANGELOG.md` | same names | |

Use `assets\StarDesktop.ico` as the icon of the setup program, `assets\wizard-large.bmp` (164 x 314) as the side banner and `assets\wizard-small.bmp` (55 x 58) as the corner image, if your version of Paquet Builder offers them.

## Shortcuts

A Start menu shortcut to `StarDesktop.exe` using `StarDesktop.ico`, an uninstall shortcut, and an optional desktop shortcut that is off by default. Working directory: the program folder. No command-line arguments.

## Things the installer must not do

Do not register StarDesktop as the Windows shell, and do not add it to Run or Startup. Registering a shell that has not been tried on the machine can leave you with a black screen. StarDesktop has its own menu for it (taskbar right-click, "Default shell and alternate shell"), with a safety net.

Do not start StarDesktop at the end of the setup by default. It opens as a shell, and the better moment for that is when the user chooses it. If you offer a "Launch now" checkbox, leave it unticked.

## The uninstaller (important)

If StarDesktop was registered as the shell, removing the program leaves Windows pointing at a file that no longer exists, which gives a black screen at the next sign-in. The uninstaller therefore has to run this before it deletes anything (Paquet Builder: a registry action or a "run program" step in the uninstall script):

- `HKEY_CURRENT_USER\Software\Microsoft\Windows NT\CurrentVersion\Winlogon`, value `Shell`: if the data contains `StarDesktop`, delete the value.
- `HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\Winlogon` (the 64-bit view on 64-bit Windows), value `Shell`: if the data contains `StarDesktop`, set it back to `explorer.exe`.

If your tool cannot test the contents of a registry value, run `powershell.exe -NoProfile -ExecutionPolicy Bypass -File "<program folder>\Install-StarDesktop.ps1" -Uninstall` as the uninstaller instead (add `Install-StarDesktop.ps1` to the files, it does this and everything else).

Also stop a running `StarDesktop.exe` first (`taskkill /f /im StarDesktop.exe`), delete the shortcuts and the program folder, and, if the user agrees, remove the settings:

- `HKEY_CURRENT_USER\Software\StarDesktop`
- `%LOCALAPPDATA%\StarDesktop` (crash log, currency cache, a downloaded `Everything64.dll`)

## Version

The product version is in `version.h` (`MS_VER_STR`). Keep the installer's version in step with it. The application ID used by the other installers is `{E937E36B-C7CA-4563-85D9-5B30E5D4FFAE}`; use the same one so an upgrade replaces the old install.
