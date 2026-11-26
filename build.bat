@echo off
setlocal
where cl >nul 2>nul
if errorlevel 1 (
  echo Microsoft C++ compiler not found.
  echo Open "x64 Native Tools Command Prompt for Visual Studio" and run this file there.
  pause
  exit /b 1
)
cl /nologo /O2 /MT /DUNICODE /D_UNICODE KeyLite.cpp /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib comctl32.lib shell32.lib advapi32.lib
if errorlevel 1 (
  echo Build failed.
  pause
  exit /b 1
)
echo.
echo Build complete: KeyLite.exe
pause
