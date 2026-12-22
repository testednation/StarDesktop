@echo off
rem Builds StarDesktopXP.exe: 32-bit Windows XP SP3 compatible edition (subsystem 5.01).
rem Uses C:\tools\w64devkit-x86 (MinGW-w64 32-bit) with -DSTAR_XP (xp-compat.h):
rem   * No hard imports on dwmapi.dll, wlanapi.dll, WinRT, or Vista+ kernel32/shell32/user32/ws2_32/msvcrt *_s APIs.
rem   * Dynamically resolves Vista+/Win10 APIs when run on newer Windows, falls back cleanly on XP SP3.
setlocal
cd /d "%~dp0"

set "MINGW32=C:\tools\w64devkit-x86\bin"
if not exist "%MINGW32%\g++.exe" (
    echo 32-bit MinGW-w64 g++ not found at %MINGW32%.
    exit /b 1
)

set "VER=dev"
for /f "tokens=3 delims= " %%v in ('findstr /c:"MS_VER_STR " version.h') do set "VER=%%~v"
echo Building StarDesktop %VER% Windows XP SP3 edition (PE32 i386, subsystem 5.01)...

"%MINGW32%\windres.exe" version.rc -O coff -o version-xp.res
if errorlevel 1 exit /b 1

"%MINGW32%\g++.exe" -std=c++20 -include version -include mingw-compat.h -O1 -s -Wa,-mbig-obj -DSTAR_XP -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -I. -fpermissive -Wno-attributes -Wno-unknown-pragmas -municode main.cpp version-xp.res "-Wl,--subsystem,windows:5.01" "-Wl,--large-address-aware" -o StarDesktopXP.exe -luser32 -lgdi32 -lgdiplus -lshell32 -lshlwapi -lole32 -loleaut32 -luuid -lcomdlg32 -ladvapi32 -lversion -liphlpapi -lws2_32 -lurlmon -lwininet -lwintrust -lwbemuuid -lcomctl32 -lsecur32 -lcrypt32 > build-xp.log 2>&1
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
    type build-xp.log
    exit /b %RC%
)
echo Built StarDesktopXP.exe
exit /b 0
