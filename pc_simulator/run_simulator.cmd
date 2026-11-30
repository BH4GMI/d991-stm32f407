@echo off
setlocal
if /i "%~1"=="--timing" set "D991_QEMU_REALTIME_CLOCK=1"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0qemu\build_pc.ps1"
if errorlevel 1 exit /b %errorlevel%
start "" "%~dp0build_current\d991_pc_simulator.exe"
