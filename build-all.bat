@echo off
rem ---------------------------------------------------------------------------
rem  StarDesktop full build: 64-bit + 32-bit + installer + self-test.
rem
rem  One command for a release. Each step reports its own errors and the run
rem  stops at the first failure; the summary at the end says which steps passed
rem  and which one broke. The step scripts are called with MS_NOPAUSE=1 and with
rem  their input redirected, so their "pause" never stops the run.
rem
rem  Code signing is picked up from sign.bat automatically (set SD_PFX or
rem  SD_THUMBPRINT first - see the header of sign.bat for the variables).
rem
rem  Set MS_NOPAUSE=1 to skip the final pause (useful from another script).
rem ---------------------------------------------------------------------------
setlocal
cd /d "%~dp0"
set "MS_NOPAUSE=1"          rem the step scripts must not stop and wait between steps

set "VER=dev"
for /f "tokens=3 delims= " %%v in ('findstr /c:"MS_VER_STR " version.h') do set "VER=%%~v"

set "FAILED="
set "DONE="
set "RC=0"

echo ===========================================================================
echo  StarDesktop %VER% - full build
echo ===========================================================================
echo.

echo [1/5] 64-bit build   (StarDesktop.exe)
call "%~dp0build.bat" x64 < nul
set "RC=%errorlevel%"
if not "%RC%"=="0" set "FAILED=%FAILED% x64"
if "%RC%"=="0" set "DONE=%DONE% x64"
if not "%RC%"=="0" goto :summary

echo.
echo [2/5] 32-bit build   (StarDesktop32.exe)
call "%~dp0build32.bat" < nul
set "RC=%errorlevel%"
if not "%RC%"=="0" set "FAILED=%FAILED% x86"
if "%RC%"=="0" set "DONE=%DONE% x86"
if not "%RC%"=="0" goto :summary

echo.
echo [3/5] installer       (dist\StarDesktop-Setup-%VER%.exe)
call "%~dp0build-installer.bat" < nul
set "RC=%errorlevel%"
if not "%RC%"=="0" set "FAILED=%FAILED% installer"
if "%RC%"=="0" set "DONE=%DONE% installer"
if not "%RC%"=="0" goto :summary

echo.
echo [4/5] portable ZIP    (dist\StarDesktop-Portable-%VER%.zip)
call "%~dp0build-portable.bat" < nul
set "RC=%errorlevel%"
if not "%RC%"=="0" set "FAILED=%FAILED% portable"
if "%RC%"=="0" set "DONE=%DONE% portable"
if not "%RC%"=="0" goto :summary

echo.
echo [5/5] self-test       (StarDesktop.exe --self-test)
if not exist StarDesktop.exe goto :noselftest
StarDesktop.exe --self-test
set "RC=%errorlevel%"
if not "%RC%"=="0" set "FAILED=%FAILED% self-test"
if "%RC%"=="0" set "DONE=%DONE% self-test"
goto :summary

:noselftest
echo   StarDesktop.exe is missing, so the self-test could not run.
set "FAILED=%FAILED% self-test"

:summary
echo.
echo ===========================================================================
if not "%FAILED%"=="" goto :bad
echo  PASSED:%DONE%
echo.
echo  Shipped files:
if exist "StarDesktop-v%VER%.exe" echo    StarDesktop-v%VER%.exe           64-bit shell
if exist "StarDesktop32-v%VER%.exe" echo    StarDesktop32-v%VER%.exe         32-bit shell
if exist "dist\StarDesktop-Setup-%VER%.exe" echo    dist\StarDesktop-Setup-%VER%.exe    installer
if exist "dist\StarDesktop-Portable-%VER%.zip" echo    dist\StarDesktop-Portable-%VER%.zip  portable ZIP (both architectures)
if exist "selftest.log" echo    selftest.log                    self-test report
echo ===========================================================================
goto :end

:bad
echo  FAILED:%FAILED%
echo  Fix the messages above, then run build-all.bat again.
echo ===========================================================================
set "RC=1"
goto :end

:end
rem %RC% must be expanded before endlocal drops it, so both go on one line.
if not "%MS_NOPAUSE%"=="1" pause
endlocal & exit /b %RC%
