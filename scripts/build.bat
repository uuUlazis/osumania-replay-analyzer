@echo off
rem Build the single executable: frontend dist -> embedded resources -> exe.
rem Layout (2026-12): this script lives in versions\<ver>\scripts\; the version
rem directory is both the source root and the git worktree. The Ninja build tree
rem and the deploy target stay outside it: build\cmake-<ver> at the workspace
rem root, exe at versions\<ver>\ManiaReplayAnalyzer.exe.
setlocal enabledelayedexpansion
set "VER=0.2.1"

rem SRC = version directory (parent of scripts\), also the git worktree root.
rem ROOT = workspace root (three levels up); build trees and release\ live there.
for %%i in ("%~dp0..") do set "SRC=%%~fi"
for %%i in ("%~dp0..\..\..") do set "ROOT=%%~fi"
set "BUILD=!ROOT!\build\cmake-!VER!"
set "VCVARS=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
set "CMAKE=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "NINJA=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
set "PNPM=C:\Users\19677\AppData\Roaming\npm\pnpm.cmd"

echo [1/3] Building frontend...
if exist "!SRC!\frontend\package.json" (
    if not exist "!SRC!\frontend\node_modules" (
        call "%PNPM%" -C "!SRC!\frontend" install --ignore-scripts || goto :fail
    )
    call "%PNPM%" -C "!SRC!\frontend" run build || goto :fail
) else (
    echo WARNING: no frontend/package.json; building shell-only
)

echo [2/3] Configuring CMake (Ninja, Release)...
cmd /c ""%VCVARS%" >nul 2>&1 && "%CMAKE%" -S "!SRC!" -B "!BUILD!" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_MAKE_PROGRAM="%NINJA%"" || goto :fail

echo [3/3] Building ManiaReplayAnalyzer...
cmd /c ""%VCVARS%" >nul 2>&1 && "%CMAKE%" --build "!BUILD!" --target ManiaReplayAnalyzer" || goto :fail

echo [4/4] Deploying (kill old instance -> copy to version dir -> fix integrity label)...
taskkill /IM ManiaReplayAnalyzer.exe /F >nul 2>&1
copy /y "!BUILD!\bin\ManiaReplayAnalyzer.exe" "!SRC!\ManiaReplayAnalyzer.exe" >nul || goto :fail
rem 项目树文件夹带有 Low Mandatory Integrity 标签(沙箱实验遗留),exe 会继承并被 SmartScreen 拦截;
rem 给 exe 设置显式 Medium 标签覆盖继承即可消除弹窗(已验证)。
icacls "!SRC!\ManiaReplayAnalyzer.exe" /setintegritylevel M >nul || goto :fail
echo.
echo Output: !SRC!\ManiaReplayAnalyzer.exe
exit /b 0

:fail
echo BUILD FAILED
exit /b 1
