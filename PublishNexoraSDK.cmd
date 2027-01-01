@echo off
setlocal EnableExtensions DisableDelayedExpansion
chcp 65001 >nul
set "ERRORLEVEL="
set "RESULT=1"
set "NOPAUSE="
if /i "%~1"=="--no-pause" set "NOPAUSE=1"
pushd "%~dp0" || goto finish
if not exist "Tools\SDK\PublishLocal.py" (
  echo 請先更新 Nexora main，再從專案根目錄執行。
  goto leave
)
set "TMPDIR=%CD%\build\tmp"
if not exist "%TMPDIR%\." mkdir "%TMPDIR%" || goto leave
set "TEMP=%TMPDIR%"
set "TMP=%TMPDIR%"
set "PYTHONUTF8=1"
echo 先檢查並更新 origin/main。本機建置與驗證通過後，將推送已提交的程式碼至 jimlee1972/Nexora main 並發布新版 SDK。
echo 記錄檔 = "%CD%\build\windows-sdk\publish.log"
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
  if not "!RESULT!"=="0" echo 更新或發布未完成。請查看上方錯誤及 publish.log。
  popd
  if not defined NOPAUSE (
    echo 請按 Q 結束。
    "%SystemRoot%\System32\choice.exe" /C Q /N
  )
  exit /b !RESULT!
)
:leave
popd
:finish
if defined NOPAUSE exit /b 1
echo 請按 Q 結束。
"%SystemRoot%\System32\choice.exe" /C Q /N
exit /b 1
