@echo off
rem Installs the built StarDesktop (no installer tool needed). Run build.bat first.
rem   install.bat             install
rem   install.bat -Desktop    install with a desktop shortcut
rem   install.bat -Uninstall  remove
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-StarDesktop.ps1" %*
