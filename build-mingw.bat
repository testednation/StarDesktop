@echo off
setlocal
cd /d "%~dp0"

set "MINGW=C:\mingw64\bin"
if not exist "%MINGW%\g++.exe" set "MINGW="
if not defined MINGW for %%g in (g++.exe) do if exist "%%~$PATH:g" set "MINGW=%%~dpg"
if not defined MINGW (
    echo MinGW-w64 g++ was not found. Add its bin folder to PATH or install it at C:\mingw64.
    exit /b 1
)

"%MINGW%\windres.exe" version.rc -O coff -o version-mingw.res
if errorlevel 1 exit /b 1

"%MINGW%\g++.exe" -std=c++20 -fcoroutines -include version -include mingw-compat.h -O1 -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -I. -fpermissive -Wno-attributes -Wno-unknown-pragmas -municode main.cpp version-mingw.res "-Wl,--subsystem,windows" -o StarDesktop-mingw.exe -luser32 -lgdi32 -lgdiplus -lshell32 -lshlwapi -lole32 -loleaut32 -luuid -lcomdlg32 -ldwmapi -ladvapi32 -lversion -liphlpapi -lws2_32 -lruntimeobject -lwlanapi -lurlmon -lwininet -lwintrust -lwbemuuid -lcomctl32 -lsecur32 -lcrypt32 > build-mingw.log 2>&1
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" type build-mingw.log
if "%RC%"=="0" echo Built StarDesktop-mingw.exe
exit /b %RC%
