@echo off
rem Builds StarDesktop with the MSVC toolset in C:\BuildTools and the Windows SDK in C:\Program Files (x86)\Windows Kits\10.
rem   build.bat        64-bit build  -> StarDesktop.exe      (needs Everything64.dll next to it for file search)
rem   build.bat x86    32-bit build  -> StarDesktop32.exe    (needs Everything32.dll next to it for file search)
rem The newest installed MSVC toolset and SDK version are found automatically (set MSVC / SDKV / SDK / BT before running to force others).
rem No parenthesized blocks are used: "Program Files (x86)" would break them.
setlocal
cd /d "%~dp0"

set "ARCH=%~1"
if "%ARCH%"=="" set "ARCH=x64"
if /i "%ARCH%"=="x64" set "ARCH=x64"
if /i "%ARCH%"=="x86" set "ARCH=x86"
if /i "%ARCH%"=="win32" set "ARCH=x86"
if "%ARCH%"=="x64" goto :archok
if "%ARCH%"=="x86" goto :archok
echo Unknown architecture "%ARCH%". Use: build.bat x64   or   build.bat x86
goto :fail
:archok

if not defined BT set "BT=C:\BuildTools"
if not defined SDK set "SDK=C:\Program Files (x86)\Windows Kits\10"

rem ---- per-architecture settings
if "%ARCH%"=="x64" goto :set64
set "OUT=StarDesktop32"
set "EVDLL=Everything32.dll"
set "CFLAGS=/Oy-"
set "LFLAGS=/LARGEADDRESSAWARE"
goto :setdone
:set64
set "OUT=StarDesktop"
set "EVDLL=Everything64.dll"
set "CFLAGS="
rem 64-bit: the linker defaults (large-address aware, high-entropy VA) are what a 64-bit process
rem wants. "/LARGEADDRESSAWARE:NO" used to be set here and it is actively harmful: it caps the
rem process at a 2 GB address space, and with security software that injects DLLs into every
rem process the image then fails to start at all (exit code 0xC0000005 before main).
set "LFLAGS="
:setdone

rem ---- optional overrides for the WinPE build (set by build-pe.bat)
if defined SD_OUT set "OUT=%SD_OUT%"
if defined SD_EXTRA_CFLAGS set "CFLAGS=%CFLAGS% %SD_EXTRA_CFLAGS%"

rem ---- newest MSVC toolset that has the headers
if defined MSVC goto :havemsvc
for /f "delims=" %%d in ('dir /b /ad /o:n "%BT%\VC\Tools\MSVC" 2^>nul') do if exist "%BT%\VC\Tools\MSVC\%%d\include\vcruntime.h" set "MSVC=%BT%\VC\Tools\MSVC\%%d"
if not defined MSVC for /f "delims=" %%d in ('dir /b /ad /o:n "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC" 2^>nul') do if exist "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\%%d\include\vcruntime.h" set "MSVC=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\%%d"
:havemsvc
if not defined MSVC goto :nocl

rem ---- compiler binary folder for this target (prefer the 64-bit host)
set "CLDIR="
if "%ARCH%"=="x64" if exist "%MSVC%\bin\Hostx64\x64\cl.exe" set "CLDIR=%MSVC%\bin\Hostx64\x64"
if "%ARCH%"=="x64" if not defined CLDIR if exist "%MSVC%\bin\Hostx86\x64\cl.exe" set "CLDIR=%MSVC%\bin\Hostx86\x64"
if "%ARCH%"=="x86" if exist "%MSVC%\bin\Hostx64\x86\cl.exe" set "CLDIR=%MSVC%\bin\Hostx64\x86"
if "%ARCH%"=="x86" if not defined CLDIR if exist "%MSVC%\bin\Hostx86\x86\cl.exe" set "CLDIR=%MSVC%\bin\Hostx86\x86"
if not defined CLDIR goto :nocltarget
if not exist "%MSVC%\lib\%ARCH%\libcmt.lib" goto :nomsvclib

rem ---- newest Windows SDK version that has both the headers and the libraries for this target
if defined SDKV goto :havesdk
for /f "delims=" %%d in ('dir /b /ad /o:n "%SDK%\Include" 2^>nul') do if exist "%SDK%\Include\%%d\um\windows.h" if exist "%SDK%\Lib\%%d\um\%ARCH%\kernel32.lib" set "SDKV=%%d"
:havesdk
if not defined SDKV goto :nosdk
if not exist "%SDK%\Include\%SDKV%\um\windows.h" goto :nosdk
if not exist "%SDK%\Lib\%SDKV%\um\%ARCH%\kernel32.lib" goto :nosdklib

echo Target:     %ARCH%
echo Using MSVC: %MSVC%
echo Using SDK:  %SDK%  (%SDKV%)

set "PATH=%CLDIR%;%MSVC%\bin\Hostx64\x64;%MSVC%\bin\Hostx86\x86;%SDK%\bin\%SDKV%\x64;%SDK%\bin\%SDKV%\x86;%PATH%"
set "INCLUDE=%~dp0;%MSVC%\include;%SDK%\Include\%SDKV%\ucrt;%SDK%\Include\%SDKV%\um;%SDK%\Include\%SDKV%\shared;%SDK%\Include\%SDKV%\cppwinrt"
set "LIB=%MSVC%\lib\%ARCH%;%SDK%\Lib\%SDKV%\ucrt\%ARCH%;%SDK%\Lib\%SDKV%\um\%ARCH%"
rem Some SDK installs ship without uuid.lib (or with one that no longer defines the COM GUIDs the
rem program links against); fall back to the per-arch stub in tmplib (the six GUIDs it needs).
set "HASUUID=1"
if not exist "%SDK%\Lib\%SDKV%\um\%ARCH%\uuid.lib" set "HASUUID=0"
if "%HASUUID%"=="1" (findstr /m "IID_IUnknown" "%SDK%\Lib\%SDKV%\um\%ARCH%\uuid.lib" >nul 2>&1 || set "HASUUID=0")
if "%HASUUID%"=="0" if exist "%~dp0tmplib\%ARCH%\uuid.lib" set "LIB=%~dp0tmplib\%ARCH%;%LIB%"

rem version number comes from version.h
set "VER=dev"
for /f "tokens=3 delims= " %%v in ('findstr /c:"MS_VER_STR " version.h') do set "VER=%%~v"
echo Building StarDesktop %VER% (%ARCH%)

rem Everything DLL (voidtools SDK) must sit next to the exe; its bitness must match the build
if exist %EVDLL% goto :havedll
if exist "%USERPROFILE%\Documents\EverythingSDK\dll\%EVDLL%" copy /y "%USERPROFILE%\Documents\EverythingSDK\dll\%EVDLL%" . >nul
:havedll
if not exist %EVDLL% echo WARNING: %EVDLL% not found - file search will be disabled in this build.

if not exist assets\StarDesktop.ico goto :noicon
rc /nologo /fo version.res version.rc
if errorlevel 1 goto :fail

cl /nologo /EHsc /O2 %CFLAGS% /std:c++17 /utf-8 /DUNICODE /D_UNICODE main.cpp version.res /Fo:main-%ARCH%.obj /Fe:%OUT%.exe /link /SUBSYSTEM:WINDOWS /MANIFEST:NO /MAP %LFLAGS% user32.lib gdi32.lib gdiplus.lib shell32.lib shlwapi.lib ole32.lib oleaut32.lib uuid.lib comdlg32.lib dwmapi.lib advapi32.lib version.lib iphlpapi.lib ws2_32.lib runtimeobject.lib
if errorlevel 1 goto :fail

rem ---- optional Authenticode signing (configure SD_PFX or SD_THUMBPRINT, see sign.bat)
rem Signing before the copy means both %OUT%.exe and the versioned copy carry the signature.
call "%~dp0sign.bat" "%OUT%.exe"
if errorlevel 1 echo WARNING: %OUT%.exe is unsigned - see the sign.bat message above.

copy /y %OUT%.exe "%OUT%-v%VER%.exe" >nul
echo.
echo Built %OUT%.exe and %OUT%-v%VER%.exe in this folder.
set "RC=0"
goto :end

:noicon
echo assets\StarDesktop.ico is missing (it is embedded as the program icon). Copy the assets folder back, or run: python assets\make_icon.py
goto :fail

:nocl
echo No MSVC toolset found under %BT%\VC\Tools\MSVC  (set BT to the folder that holds VC\Tools\MSVC, or MSVC to a toolset folder).
goto :fail

:nocltarget
echo cl.exe for target %ARCH% not found under %MSVC%\bin
echo (for a 32-bit build the "MSVC v14x x64/x86 build tools" component must be installed - it includes the x86 target).
goto :fail

:nomsvclib
echo The %ARCH% C runtime libraries are missing: %MSVC%\lib\%ARCH%\libcmt.lib
echo (install the MSVC build tools component for %ARCH%).
goto :fail

:nosdk
echo No Windows SDK with headers and %ARCH% libraries found under %SDK%\Include
echo (set SDK to the Windows Kits\10 folder, or SDKV to a version such as 10.0.26100.0).
goto :fail

:nosdklib
echo Windows SDK %SDKV% headers were found but not its %ARCH% libraries: Lib\%SDKV%\um\%ARCH%\kernel32.lib is missing.
goto :fail

:fail
echo.
echo Build failed. Copy the messages above and send them back.
set "RC=1"

:end
rem An explicit exit code: callers (build-all.bat) must not have to guess it from the last
rem command that ran, and "pause" plus "echo" would hide it anyway.
rem if not "%MS_NOPAUSE%"=="1" pause
exit /b %RC%
