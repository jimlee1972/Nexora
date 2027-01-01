@echo off
setlocal EnableExtensions DisableDelayedExpansion
chcp 65001 >nul
if not defined SystemRoot if defined windir set "SystemRoot=%windir%"
set "ERRORLEVEL="
set "RESULT=1"
set "NOPAUSE="
if /i "%~1"=="--no-pause" set "NOPAUSE=1"
pushd "%~dp0" || goto finish
if not exist "Tools\SDK\PublishLocal.py" (
  echo Update Nexora main and run from the project root.
  goto leave
)
set "TMPDIR=%CD%\build\tmp"
if not exist "%TMPDIR%\." mkdir "%TMPDIR%" || goto leave
set "TEMP=%TMPDIR%"
set "TMP=%TMPDIR%"
set "PYTHONUTF8=1"
set "NX_PYTHON=python.exe"
where py.exe >nul 2>&1
if not errorlevel 1 set "NX_PYTHON=py.exe -3"
rem Parse the whole tail before Git can replace this CMD during the fast-forward.
setlocal EnableDelayedExpansion
(
  %NX_PYTHON% -B -u -X utf8 "Tools\SDK\PublishLocal.py" --update-main
  set "RESULT=!ERRORLEVEL!"
  if "!RESULT!"=="0" (
    %NX_PYTHON% -B -u -X utf8 "Tools\SDK\PublishLocal.py"
    set "RESULT=!ERRORLEVEL!"
  )
  if not "!RESULT!"=="0" echo Update or publication failed. See the error above and publish.log.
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
if defined NOPAUSE exit /b 1
echo Press Q to exit.
"%SystemRoot%\System32\choice.exe" /C Q /N
exit /b 1
