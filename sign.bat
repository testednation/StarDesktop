@echo off
rem ---------------------------------------------------------------------------
rem  StarDesktop code signing helper (Authenticode).
rem
rem  StarDesktop registers itself in Winlogon and the installer writes to HKLM,
rem  so an unsigned build collects SmartScreen and antivirus warnings. Sign the
rem  binaries and those go away.
rem
rem  Configure ONE of these, then build.bat / build-installer.bat pick it up:
rem
rem    SD_PFX             full path to a .pfx / .p12 file
rem    SD_PFX_PASSWORD    its password (omit for a passwordless file)
rem  or
rem    SD_THUMBPRINT      SHA-1 thumbprint of a code-signing certificate that is
rem                       already in the certificate store
rem    SD_MACHINE_STORE   set to 1 to search the machine store instead of the user store
rem
rem  Optional:
rem    SD_TIMESTAMP       RFC 3161 timestamp server (default http://timestamp.digicert.com)
rem    SD_SIGNTOOL        full path to signtool.exe (found automatically otherwise)
rem
rem  Usage:  sign.bat <file> [more files...]
rem
rem  With nothing configured the script prints a notice and exits 0, so the build
rem  scripts can always call it without a "did I configure signing?" branch.
rem ---------------------------------------------------------------------------
setlocal
cd /d "%~dp0"

if "%~1"=="" goto :usage

if not defined SD_TIMESTAMP set "SD_TIMESTAMP=http://timestamp.digicert.com"
if not defined SDK set "SDK=C:\Program Files (x86)\Windows Kits\10"

rem ---- find signtool.exe (newest SDK that ships one, then PATH)
if defined SD_SIGNTOOL goto :havesign
for /f "delims=" %%d in ('dir /b /ad /o:n "%SDK%\bin" 2^>nul') do if exist "%SDK%\bin\%%d\x64\signtool.exe" set "SD_SIGNTOOL=%SDK%\bin\%%d\x64\signtool.exe"
if defined SD_SIGNTOOL goto :havesign
for /f "delims=" %%p in ('where signtool 2^>nul') do if not defined SD_SIGNTOOL set "SD_SIGNTOOL=%%p"
:havesign

rem ---- nothing configured: leave the files alone
if not defined SD_PFX if not defined SD_THUMBPRINT goto :nosign
if not defined SD_SIGNTOOL goto :notool

rem ---- build the argument list once (quotes inside "set "X=..."" are kept)
set "ARGS=sign /fd sha256 /tr "%SD_TIMESTAMP%" /td sha256"
if defined SD_PFX set "ARGS=%ARGS% /f "%SD_PFX%""
if defined SD_PFX if defined SD_PFX_PASSWORD set "ARGS=%ARGS% /p "%SD_PFX_PASSWORD%""
if not defined SD_PFX set "ARGS=%ARGS% /sha1 %SD_THUMBPRINT%"
if defined SD_MACHINE_STORE if not "%SD_MACHINE_STORE%"=="0" set "ARGS=%ARGS% /sm"

if defined SD_PFX echo Signing with certificate file: %SD_PFX%
if not defined SD_PFX echo Signing with certificate: %SD_THUMBPRINT%

:signloop
"%SD_SIGNTOOL%" %ARGS% "%~1"
if errorlevel 1 goto :signfail
"%SD_SIGNTOOL%" verify /pa "%~1" >nul 2>&1
if errorlevel 1 goto :verifyfail
echo   signed  %~1
shift
if not "%~1"=="" goto :signloop
endlocal & exit /b 0

:usage
echo Usage: sign.bat ^<file^> [more files...]
echo.
echo Set SD_PFX (and SD_PFX_PASSWORD), or SD_THUMBPRINT, before calling this.
endlocal & exit /b 2

:nosign
echo Code signing skipped: no certificate configured.
echo   Set SD_PFX to a .pfx file (plus SD_PFX_PASSWORD), or SD_THUMBPRINT to the
echo   SHA-1 thumbprint of a certificate in your store, to sign the build.
echo   See the header of sign.bat, or README.md, for the full list of variables.
endlocal & exit /b 0

:notool
echo Code signing was requested but signtool.exe could not be found.
echo   Install the Windows SDK "Signing Tools" component, or set SD_SIGNTOOL to
echo   the full path of signtool.exe.
endlocal & exit /b 1

:signfail
echo FAILED to sign %~1 - see the signtool message above.
endlocal & exit /b 1

:verifyfail
echo %~1 was signed but the signature did not verify.
endlocal & exit /b 1
