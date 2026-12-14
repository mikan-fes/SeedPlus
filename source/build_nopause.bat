@echo off
call "%~dp0build.bat" --no-pause
exit /b %errorlevel%
