@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
cd /d "%~dp0"
if "%NAVEXE%"=="" set NAVEXE=navbuild.exe
if not exist ..\..\build mkdir ..\..\build
cl /nologo /std:c++17 /EHsc /O2 /MT /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS navbuild.cpp /Fo..\..\build\navbuild.obj /Fe..\..\build\%NAVEXE% /link cabinet.lib >..\..\build\navbuild.log 2>&1
if errorlevel 1 (type ..\..\build\navbuild.log & exit /b 1)
echo Built build\navbuild.exe
