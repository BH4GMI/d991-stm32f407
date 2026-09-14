@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0qemu\build_pc.ps1"
if errorlevel 1 exit /b %errorlevel%
start "" "%~dp0build\d991_pc_simulator.exe"
