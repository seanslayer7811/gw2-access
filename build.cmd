@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
cd /d "%~dp0"
if not exist build mkdir build
cl /nologo /std:c++17 /EHa /O2 /MT /W3 /LD /utf-8 /D_CRT_SECURE_NO_WARNINGS /DUNICODE /D_UNICODE src\native\gw2access.cpp /Fobuild\gw2access.obj /Febuild\version.dll /link /DEF:src\native\version.def user32.lib ole32.lib shell32.lib cabinet.lib /IMPLIB:build\version.lib >build\compile.log 2>&1
if errorlevel 1 (type build\compile.log & exit /b 1)
echo Built build\version.dll
