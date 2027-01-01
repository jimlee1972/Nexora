@echo off
setlocal EnableExtensions DisableDelayedExpansion
chcp 65001 >nul
set "ERRORLEVEL="
set "RESULT=1"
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
echo 本機建置與驗證通過後，將推送已提交的程式碼至 jimlee1972/Nexora main 並發布新版 SDK。
echo 記錄檔 = "%CD%\build\windows-sdk\publish.log"
where py.exe >nul 2>&1
if errorlevel 1 goto python
py.exe -3 -B -u -X utf8 "Tools\SDK\PublishLocal.py"
goto done
:python
python.exe -B -u -X utf8 "Tools\SDK\PublishLocal.py"
:done
set "RESULT=%ERRORLEVEL%"
if not "%RESULT%"=="0" echo 發布未完成。請查看上方錯誤及 "%CD%\build\windows-sdk\publish.log"。
:leave
popd
:finish
if /i "%~1"=="--no-pause" goto exit
echo 請按 Q 結束。
"%SystemRoot%\System32\choice.exe" /C Q /N
:exit
exit /b %RESULT%
