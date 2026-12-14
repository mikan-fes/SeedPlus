@echo off
if defined VSCMD_VER if /I "%VSCMD_ARG_TGT_ARCH%"=="x86" exit /b 0
set "SEEDPLUS_VS="
for /f "usebackq delims=" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "SEEDPLUS_VS=%%I"
if not defined SEEDPLUS_VS (
  echo Visual Studio C++ build tools not found.
  exit /b 1
)
call "%SEEDPLUS_VS%\VC\Auxiliary\Build\vcvars32.bat"
exit /b %errorlevel%
