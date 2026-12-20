@echo off
rem Build Map3D (Release) bang Qt 5.12.12 MSVC + qmake + jom
setlocal
set QTDIR=C:\Qt\Qt5.12.12\5.12.12\msvc2017_64
set JOM=C:\Qt\Qt5.12.12\Tools\QtCreator\bin\jom\jom.exe
set VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set VSDIR=%%i
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set PATH=%QTDIR%\bin;%PATH%

if not exist "%~dp0build" mkdir "%~dp0build"
cd /d "%~dp0build"
qmake "%~dp0Map3D.pro" -spec win32-msvc "CONFIG+=release" || exit /b 1
"%JOM%" /nologo || exit /b 1
windeployqt --release --no-translations --no-compiler-runtime release\Map3D.exe >nul
echo.
echo Build OK: %~dp0build\release\Map3D.exe
