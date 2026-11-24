@echo off
rem ---------------------------------------------------------------------------
rem  StarDesktop WinPE build: x64 + x86 binaries with no hard dependency on
rem  wlanapi.dll or comctl32.dll (stock WinPE ships neither). Those two are
rem  resolved at runtime; Wi-Fi simply reports unavailable when absent.
rem  Output: StarDesktopPE.exe / StarDesktopPE32.exe
rem ---------------------------------------------------------------------------
setlocal
cd /d "%~dp0"
set "VER=dev"
for /f "tokens=3 delims= " %%v in ('findstr /c:"MS_VER_STR " version.h') do set "VER=%%~v"

echo Building StarDesktop %VER% WinPE edition...

echo [1/2] x64 WinPE build
set "SD_OUT=StarDesktopPE"
set "SD_EXTRA_CFLAGS=/DSTAR_PE"
call "%~dp0build.bat" x64 < nul
if errorlevel 1 goto :fail
set "SD_OUT="
set "SD_EXTRA_CFLAGS="

echo.
echo [2/2] x86 WinPE build
set "SD_OUT=StarDesktopPE32"
set "SD_EXTRA_CFLAGS=/DSTAR_PE"
call "%~dp0build.bat" x86 < nul
if errorlevel 1 goto :fail
set "SD_OUT="
set "SD_EXTRA_CFLAGS="

echo.
echo WinPE build complete:
if exist StarDesktopPE.exe    echo   StarDesktopPE.exe    (x64, %VER%)
if exist StarDesktopPE32.exe  echo   StarDesktopPE32.exe  (x86, %VER%)
endlocal & exit /b 0

:fail
echo WinPE build FAILED.
endlocal & exit /b 1
