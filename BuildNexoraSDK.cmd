@echo off
setlocal EnableExtensions DisableDelayedExpansion
chcp 65001 >nul
if not defined SystemRoot if defined windir set "SystemRoot=%windir%"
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
if exist "%DIR%\Tools\SDK\UpdateMain.py" goto enter
rem Bootstrap managed clones created before the shared updater was introduced.
git.exe -C "%DIR%" fetch --no-tags origin main || goto leave
git.exe -C "%DIR%" merge --ff-only --no-autostash --no-overwrite-ignore FETCH_HEAD || goto leave
:enter
cd /d "%DIR%" || goto leave
goto project
:missing_git
echo Install Git for Windows.
goto leave
:unmanaged
echo Nexora-local has local changes or is unmanaged. Use another empty directory.
goto leave
:stale
echo Update Nexora or place this CMD in an empty directory.
goto leave
:project
if not exist "Tools\SDK\UpdateMain.py" goto stale
if not exist "Tools\SDK\BuildLocal.py" goto stale
set "TMPDIR=%CD%\build\tmp"
if not exist "%TMPDIR%\." mkdir "%TMPDIR%" || goto leave
set "TEMP=%TMPDIR%"
set "TMP=%TMPDIR%"
echo Nexora SDK project = "%CD%"
echo Temporary directory = "%TMPDIR%"
echo Update and build logs = "%CD%\build\windows-sdk"
set "NX_PYTHON=python.exe"
where py.exe >nul 2>&1
if not errorlevel 1 set "NX_PYTHON=py.exe -3"
rem Parse the remaining commands before Git can replace this launcher.
setlocal EnableDelayedExpansion
(
  %NX_PYTHON% -B -u -X utf8 "Tools\SDK\UpdateMain.py"
  set "RESULT=!ERRORLEVEL!"
  if "!RESULT!"=="0" (
    %NX_PYTHON% -B -u -X utf8 "Tools\SDK\BuildLocal.py"
    set "RESULT=!ERRORLEVEL!"
    if not "!RESULT!"=="0" echo SDK build failed. See the error above and build.log.
  ) else (
    echo Update failed. Build skipped. See the error above and update.log.
  )
  popd
  if not defined NOPAUSE (
    echo Press Q to exit.
    "%SystemRoot%\System32\choice.exe" /C Q /N
  )
  exit /b !RESULT!
)
:leave
popd
:finish
if defined NOPAUSE goto exit
echo Press Q to exit.
"%SystemRoot%\System32\choice.exe" /C Q /N
:exit
exit /b %RESULT%
