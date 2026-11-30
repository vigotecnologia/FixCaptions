@echo off
rem Compila o FixCaptions com o MSVC (Visual Studio 2019 ou superior).
setlocal
set "VS="
"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath > "%TEMP%\fixcaptions_vs.txt"
set /p VS=<"%TEMP%\fixcaptions_vs.txt"
del "%TEMP%\fixcaptions_vs.txt" >nul 2>&1
if not defined VS (echo Visual Studio nao encontrado. & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist bin mkdir bin
rem Icone: se res\app.ico nao existir, e gerado por tools\make_icon.ps1
if not exist res\app.ico powershell -NoProfile -ExecutionPolicy Bypass -File tools\make_icon.ps1 || exit /b 1
rc /nologo /c65001 /fo bin\app.res res\app.rc || exit /b 1
cl /nologo /std:c++17 /O2 /GL /Gy /W4 /EHsc /utf-8 /DUNICODE /D_UNICODE src\main.cpp bin\app.res /Fo:bin\ /Fe:bin\FixCaptions.exe /link /SUBSYSTEM:WINDOWS /LTCG /OPT:REF /OPT:ICF