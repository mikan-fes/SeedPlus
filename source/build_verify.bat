@echo off
setlocal
cd /d "%~dp0"
call "%~dp0configure_msvc.bat"
if errorlevel 1 exit /b 1
if not exist bin mkdir bin
cl.exe /nologo /utf-8 /EHsc /std:c++17 /O2 /Fo:bin\regression_tests.obj /Fe:bin\regression_tests.exe regression_tests.cpp user32.lib advapi32.lib kernel32.lib comctl32.lib gdi32.lib gdiplus.lib comdlg32.lib shell32.lib /link /SUBSYSTEM:CONSOLE /BASE:0x10000000 /DYNAMICBASE:NO
if errorlevel 1 exit /b 1
bin\regression_tests.exe
if errorlevel 1 exit /b 1
cl.exe /nologo /utf-8 /EHsc /std:c++17 /O2 /Fo:bin\game_menu_tests.obj /Fe:bin\game_menu_tests.exe game_menu_tests.cpp user32.lib advapi32.lib kernel32.lib comctl32.lib gdi32.lib shell32.lib /link /SUBSYSTEM:CONSOLE
if errorlevel 1 exit /b 1
bin\game_menu_tests.exe
if errorlevel 1 exit /b 1
cl.exe /nologo /utf-8 /EHsc /std:c++17 /O2 /Fo:bin\remaining_turns_tests.obj /Fe:bin\remaining_turns_tests.exe remaining_turns_tests.cpp /link /SUBSYSTEM:CONSOLE /BASE:0x10000000 /DYNAMICBASE:NO
if errorlevel 1 exit /b 1
bin\remaining_turns_tests.exe
if errorlevel 1 exit /b 1
cl.exe /nologo /utf-8 /EHsc /std:c++20 /O2 /Fo:bin\overlay_tests.obj /Fe:bin\overlay_tests.exe overlay_tests.cpp user32.lib advapi32.lib kernel32.lib comctl32.lib gdi32.lib gdiplus.lib comdlg32.lib shell32.lib /link /SUBSYSTEM:CONSOLE /BASE:0x10000000 /DYNAMICBASE:NO
if errorlevel 1 exit /b 1
mt.exe -manifest SeedPlus.exe.manifest -outputresource:bin\overlay_tests.exe;1
if errorlevel 1 exit /b 1
bin\overlay_tests.exe
exit /b %errorlevel%
