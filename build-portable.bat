@echo off
rem Builds dist\StarDesktop-Portable-<version>.zip: both shells, both Everything DLLs, the docs and the icon.
rem Run build.bat and build32.bat first. No external tool is needed - PowerShell's own ZIP support is used,
rem so this works on a clean Windows install without 7-Zip.
rem Set MS_NOPAUSE=1 to skip the final pause (build-all.bat does this).
setlocal
cd /d "%~dp0"

if not exist StarDesktop.exe goto :nobuild
if not exist StarDesktop32.exe goto :nobuild32

set "VER=dev"
for /f "tokens=3 delims= " %%v in ('findstr /c:"MS_VER_STR " version.h') do set "VER=%%~v"
echo Building the portable ZIP for StarDesktop %VER%

if not exist dist mkdir dist
set "ZIP=dist\StarDesktop-Portable-%VER%.zip"

powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$ErrorActionPreference='Stop';" ^
  "$d='%~dp0'.TrimEnd('\');" ^
  "$zip=Join-Path $d '%ZIP%';" ^
  "if(Test-Path -LiteralPath $zip){ Remove-Item -LiteralPath $zip -Force };" ^
  "$items=@(@{s='StarDesktop.exe';d='StarDesktop.exe'},@{s='StarDesktop32.exe';d='StarDesktop32.exe'},@{s='Everything64.dll';d='Everything64.dll'},@{s='Everything32.dll';d='Everything32.dll'},@{s='README.md';d='README.md'},@{s='CHANGELOG.md';d='CHANGELOG.md'},@{s='LICENSE';d='LICENSE'},@{s='assets\StarDesktop-512.png';d='assets/StarDesktop-512.png'});" ^
  "Add-Type -AssemblyName System.IO.Compression.FileSystem;" ^
  "$a=[System.IO.Compression.ZipFile]::Open($zip,'Create');" ^
  "try { foreach($i in $items){ $src=Join-Path $d $i.s; if(-not (Test-Path -LiteralPath $src)){ throw ('missing: ' + $src) }; [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($a,$src,$i.d,[System.IO.Compression.CompressionLevel]::Optimal) } } finally { $a.Dispose() }"
if errorlevel 1 goto :fail

echo.
echo Done: %ZIP%
set "RC=0"
goto :end

:nobuild
echo StarDesktop.exe not found. Run build.bat first.
goto :fail

:nobuild32
echo StarDesktop32.exe not found. Run build32.bat first.
goto :fail

:fail
echo.
echo The portable ZIP was not built.
set "RC=1"

:end
if not "%MS_NOPAUSE%"=="1" pause
exit /b %RC%