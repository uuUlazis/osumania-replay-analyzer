@echo off
rem Run the unit-test targets (run_tests) for this version.
rem Layout (2026-12): script lives in versions\<ver>\scripts\; version dir = source
rem root; build tree = workspace-root build\cmake-<ver> (configure with scripts\build.bat).
setlocal enabledelayedexpansion
set "VER=0.2.1"

rem SRC = version directory (parent of scripts\), also the git worktree root.
rem ROOT = workspace root (three levels up); build trees and release\ live there.
for %%i in ("%~dp0..") do set "SRC=%%~fi"
for %%i in ("%~dp0..\..\..") do set "ROOT=%%~fi"
set "BUILD=!ROOT!\build\cmake-!VER!"
set "VCVARS=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
set "CMAKE=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

cmd /c ""%VCVARS%" >nul 2>&1 && "%CMAKE%" --build "!BUILD!" --target run_tests" || goto :fail
exit /b 0

:fail
echo TESTS BUILD/RUN FAILED
exit /b 1
