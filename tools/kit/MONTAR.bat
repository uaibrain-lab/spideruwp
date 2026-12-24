@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0montar.ps1" %*
pause
