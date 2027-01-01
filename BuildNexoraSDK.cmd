@echo off
setlocal EnableExtensions DisableDelayedExpansion
chcp 65001 >nul
set "ERRORLEVEL="
set "RESULT=1"
set "NOPAUSE="
if /i "%~1"=="--no-pause" set "NOPAUSE=1"
pushd "%~dp0" || goto finish
where git.exe >nul 2>&1 || goto missing_git
if exist "Tools\SDK\SDK.py" goto project
if exist "CMakeLists.txt" goto stale
set "REPO=https://github.com/jimlee1972/Nexora.git"
set "DIR=Nexora-local"
if exist "%DIR%" goto update
git.exe clone -c core.longpaths=true -c core.autocrlf=false --depth 1 --single-branch --branch main "%REPO%" "%DIR%" || goto leave
git.exe -C "%DIR%" config --local nexora.managedsdk true || goto leave
goto enter
:update
git.exe -C "%DIR%" config --local --get nexora.managedsdk | findstr.exe /x /c:"true" >nul || goto unmanaged
git.exe -C "%DIR%" remote get-url origin | findstr.exe /l /x /c:"%REPO%" >nul || goto unmanaged
git.exe -C "%DIR%" branch --show-current | findstr.exe /x /c:"main" >nul || goto unmanaged
git.exe -C "%DIR%" diff --quiet HEAD -- || goto unmanaged
git.exe -C "%DIR%" fetch --no-tags origin main || goto leave
git.exe -C "%DIR%" merge --ff-only FETCH_HEAD || goto leave
:enter
cd /d "%DIR%" || goto leave
:project
if not exist "Tools\SDK\BuildLocal.py" goto stale
set "TMPDIR=%CD%\build\tmp"
if not exist "%TMPDIR%\." mkdir "%TMPDIR%" || goto leave
set "TEMP=%TMPDIR%"
set "TMP=%TMPDIR%"
echo Nexora SDK 專案 = "%CD%"
echo 暫存資料夾 = "%TMPDIR%"
where py.exe >nul 2>&1
if errorlevel 1 goto python
py.exe -3 -B -X utf8 "Tools\SDK\BuildLocal.py"
goto done
:python
python.exe -B -X utf8 "Tools\SDK\BuildLocal.py"
:done
set "RESULT=%ERRORLEVEL%"
if not "%RESULT%"=="0" echo SDK 建置失敗，請查看上方訊息與 "%CD%\build\windows-sdk\build.log"。
goto leave
:missing_git
echo 請安裝 Git for Windows。
goto leave
:unmanaged
echo Nexora-local 有本機修改或不是此工具管理的副本，已保留原檔。請使用另一個空資料夾。
goto leave
:stale
echo 請更新 Nexora 專案，或將這個 CMD 放到空資料夾。
:leave
popd
:finish
if defined NOPAUSE goto exit
echo 請按 Q 結束。
"%SystemRoot%\System32\choice.exe" /C Q /N <CON
if errorlevel 2 pause <CON
:exit
exit /b %RESULT%
