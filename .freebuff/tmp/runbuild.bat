@echo off
set "MS_NOPAUSE=1"
set "BT=C:\Program Files\Microsoft Visual Studio\18\Community"
call "C:\Users\Administrator\Documents\StarDesktop\build.bat" x64
echo BUILD_EXIT=%ERRORLEVEL%
