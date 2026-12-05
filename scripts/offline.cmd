@echo off
setlocal
cd /d "%~dp0.."
"%~dp0..\venv\Scripts\python.exe" "%~dp0..\VTIHubBot.py" --offline >> "%~dp0..\logs\offline.log" 2>&1
