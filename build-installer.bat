@echo off
rem Builds dist\StarDesktop-Setup-<version>.exe with Inno Setup 6.3 or newer (free, https://jrsoftware.org/isdl.php).
rem Build the program first: build.bat (64-bit) and / or build32.bat (32-bit). If both exist, one installer carries both.
rem Set ISCC to the full path of ISCC.exe if it is not found automatically.
rem No parenthesized blocks are used: "Program Files (x86)" would break them.
setlocal
cd /d "%~dp0"

if not exist StarDesktop.exe if not exist StarDesktop32.exe goto :nobuild

if defined ISCC goto :haveiscc
if not defined ISCC if exist "%ProgramFiles(x86)%\Inno Setup 7\ISCC.exe" set "ISCC=%ProgramFiles(x86)%\Inno Setup 7\ISCC.exe"
if not defined ISCC if exist "%ProgramFiles%\Inno Setup 7\ISCC.exe" set "ISCC=%ProgramFiles%\Inno Setup 7\ISCC.exe"
if not defined ISCC if exist "%LOCALAPPDATA%\Programs\Inno Setup 7\ISCC.exe" set "ISCC=%LOCALAPPDATA%\Programs\Inno Setup 7\ISCC.exe"
if not defined ISCC if exist "%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe" set "ISCC=%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe"
if not defined ISCC if exist "%ProgramFiles%\Inno Setup 6\ISCC.exe" set "ISCC=%ProgramFiles%\Inno Setup 6\ISCC.exe"
if not defined ISCC if exist "%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe" set "ISCC=%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe"
if not defined ISCC if exist "%LOCALAPPDATA%\Inno Setup 6\ISCC.exe" set "ISCC=%LOCALAPPDATA%\Inno Setup 6\ISCC.exe"
rem last resort: the location the installer recorded when it was installed
if defined ISCC goto :haveiscc
for /f "tokens=2,*" %%a in ('reg query "HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Inno Setup 7_is1" /v InstallLocation 2^>nul ^| findstr /i InstallLocation') do if not defined ISCC if exist "%%b\ISCC.exe" set "ISCC=%%b\ISCC.exe"
if defined ISCC goto :haveiscc
for /f "tokens=2,*" %%a in ('reg query "HKCU\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Inno Setup 7_is1" /v InstallLocation 2^>nul ^| findstr /i InstallLocation') do if not defined ISCC if exist "%%b\ISCC.exe" set "ISCC=%%b\ISCC.exe"
if defined ISCC goto :haveiscc
for /f "tokens=2,*" %%a in ('reg query "HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Inno Setup 6_is1" /v InstallLocation 2^>nul ^| findstr /i InstallLocation') do if not defined ISCC if exist "%%b\ISCC.exe" set "ISCC=%%b\ISCC.exe"
if defined ISCC goto :haveiscc
for /f "tokens=2,*" %%a in ('reg query "HKCU\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Inno Setup 6_is1" /v InstallLocation 2^>nul ^| findstr /i InstallLocation') do if not defined ISCC if exist "%%b\ISCC.exe" set "ISCC=%%b\ISCC.exe"
:haveiscc
if not defined ISCC goto :noiscc
if not exist "%ISCC%" goto :noiscc

set "VER=dev"
for /f "tokens=3 delims= " %%v in ('findstr /c:"MS_VER_STR " version.h') do set "VER=%%~v"
echo Using Inno Setup: %ISCC%
echo Building the installer for StarDesktop %VER%

rem ---- optional Authenticode signing of the setup and the uninstaller
rem The "stardesktop" tool name points back at sign.bat, which owns every decision
rem (which certificate, which timestamp server). Without a certificate it is not
rem defined at all, so the .iss compiles unsigned.
set "SIGNARG="
if defined SD_PFX set "SIGNARG=/DSIGN=1 /Sstardesktop=%~dp0sign.bat $f"
if defined SD_THUMBPRINT set "SIGNARG=/DSIGN=1 /Sstardesktop=%~dp0sign.bat $f"
if defined SIGNARG echo Code signing the setup with sign.bat

"%ISCC%" /Qp /DAppVer=%VER% %SIGNARG% installer\StarDesktop.iss
if errorlevel 1 goto :fail

echo.
echo Done: dist\StarDesktop-Setup-%VER%.exe
set "RC=0"
goto :end

:nobuild
echo StarDesktop.exe / StarDesktop32.exe not found. Run build.bat (or build32.bat) first.
goto :fail

:noiscc
echo Inno Setup 6 or 7 not found. Install it from https://jrsoftware.org/isdl.php (free), or set ISCC to the full path of ISCC.exe.
echo Without it, installer\install.bat installs the built files without any extra tool.
goto :fail

:fail
echo.
echo The installer was not built.
set "RC=1"

:end
rem An explicit exit code: callers (build-all.bat) must not have to guess it from the last
rem command that ran, and "pause" plus "echo" would hide it anyway.
if not "%MS_NOPAUSE%"=="1" pause
exit /b %RC%
