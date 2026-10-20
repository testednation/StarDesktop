@echo off
rem 32-bit build shortcut: same as "build.bat x86" (produces StarDesktop32.exe).
call "%~dp0build.bat" x86
exit /b %errorlevel%
