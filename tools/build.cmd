@echo off
rem Builds the core and the app into build\release, then puts the Qt runtime beside UltimateArcade.exe.
rem   tools\build.cmd            (Release)
rem   tools\build.cmd Debug
setlocal
set "ROOT=%~dp0.."
set "CFG=%~1"
if "%CFG%"=="" set "CFG=Release"
set "OUT=%ROOT%\build\%CFG%"
call "%~dp0vsenv.cmd" cmake -S "%ROOT%" -B "%OUT%" -G Ninja -DCMAKE_BUILD_TYPE=%CFG% || exit /b 1
call "%~dp0vsenv.cmd" cmake --build "%OUT%" --parallel || exit /b 1
rem the Qt that CMake found: its Qt6_DIR is <qt>\lib\cmake\Qt6
for /f "usebackq tokens=1,* delims==" %%a in (`findstr /b /c:"Qt6_DIR:" "%OUT%\CMakeCache.txt"`) do set "QT6DIR=%%b"
if not exist "%OUT%\app\Qt6Quick.dll" if not exist "%OUT%\app\Qt6Quickd.dll" (
    "%QT6DIR%\..\..\..\bin\windeployqt.exe" --no-translations --no-system-d3d-compiler --no-opengl-sw ^
        --qmldir "%ROOT%\app\qml" "%OUT%\app\UltimateArcade.exe" || exit /b 1
)
echo Built %OUT%\app\UltimateArcade.exe
