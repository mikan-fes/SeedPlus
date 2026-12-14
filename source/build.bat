@echo off
setlocal
cd /d "%~dp0"
call "%~dp0configure_msvc.bat"
if errorlevel 1 goto failed
if not exist bin mkdir bin
rc.exe /nologo /fo bin\SeedPlus.res SeedPlus.rc
if errorlevel 1 goto failed
rem Embed at link time: a separate linker manifest would overwrite our source manifest.
cl.exe /nologo /utf-8 /EHsc /std:c++17 /O2 /Fo:bin\main.obj /Fe:SeedPlus.exe main.cpp bin\SeedPlus.res user32.lib advapi32.lib kernel32.lib comctl32.lib gdi32.lib gdiplus.lib comdlg32.lib shell32.lib /link /MANIFEST:EMBED /MANIFESTINPUT:SeedPlus.exe.manifest
if errorlevel 1 goto failed
echo Build Succeeded!
if /I not "%~1"=="--no-pause" pause
exit /b 0
:failed
echo Build Failed!
if /I not "%~1"=="--no-pause" pause
exit /b 1
